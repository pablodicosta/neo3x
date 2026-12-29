// SPDX-License-Identifier: GPL-2.0-or-later
// A QEMU plugin for the reference VM: watches the original Windows 3.1 at the
// level of its modules. tools/w31probe.py writes its configuration, starts it
// and explains its log.
//
//   -plugin file=w31probe.so,config=FILE,log=FILE
//
// Configuration, one item per line, numbers in hexadecimal:
//   L address            linear address of the LDT (Standard mode has no paging)
//   G address            and of the GDT, which has the stack of interrupts
//   K selector           a segment of KERNEL. Its code is not watched; what other
//                        code reads and writes in it is logged, like their
//                        accesses to task databases, module tables and PSPs
//   W selector ip name   log calls of this function, and their returns
//   V selector ip name   the same, but only calls by KERNEL's own code
//   P name word new-name the far pointer in this argument word of that function
//                        is a function too: log its calls as new-name
// The first call of a function named start:... ends KERNEL's own start; all
// segments that ran code before it count as KERNEL's.
// Log:
//   K selector           such a segment, not named in the configuration
//   C id name task-ss sp caller-cs caller-ip ax bx cx dx si di bp ds es w0..w11
//       a call; w0.. are the words above the return address
//   R id ax bx cx dx ds es sp   its return
//   M cs ip selector kind r|w count lowest-offset highest-offset     at the end
//       kind, by the block's signature when it was accessed: T task database,
//       N module table, P program segment prefix, K a segment of KERNEL,
//       S the same while it was also the stack segment; and where KERNEL keeps
//       a local heap inside a module's own data segment: I the first 16 bytes
//       of that segment, H the heap's description, E an entry of its handle
//       table, A the header of a block (offsets from the start of that part)
//   X cs ip opcode int-number ax count     at the end: instructions outside
//       KERNEL that neo3x has to serve (INT, IN, OUT, CLI, STI, HLT)
#include <glib.h>
#include <inttypes.h>
#include <qemu-plugin.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

enum { EAX, EBX, ECX, EDX, ESI, EDI, EBP, ESP, CS, SS, DS, ES, REGISTERS };
static const char *const register_names[REGISTERS] = {"eax", "ebx", "ecx", "edx", "esi", "edi",
                                                      "ebp", "esp", "cs",  "ss",  "ds",  "es"};
static struct qemu_plugin_register *handles[REGISTERS]; // null is a valid handle: that of EAX
static bool found[REGISTERS];
static GByteArray *buffer;
static FILE *out;
static uint64_t ldt, gdt;
static bool kernel[8192];
static GHashTable *watched; // selector << 16 | ip -> name
static GHashTable *callbacks; // name -> struct callback
static GHashTable *only_from_kernel; // names
static bool kernel_started;
static GHashTable *accesses; // struct access -> itself
static GHashTable *traps; // struct trap -> itself

struct segment
{
    uint32_t base, limit;
    uint8_t type;
};
struct access
{
    uint16_t cs, ip, selector, store, kind, unused; // the key: access_hash, access_equal
    uint32_t low, high;
    uint64_t count;
};
struct trap
{
    uint16_t cs, ip, opcode, number, ax, unused; // the key: trap_hash, access_equal
    uint64_t count;
};
struct callback
{
    unsigned word;
    char name[64];
};
struct pending
{
    unsigned id;
    uint16_t cs, ip, ss, sp;
};
static struct pending waiting[1024];
static unsigned waiting_count, next_id;

static uint32_t reg(int which)
{
    uint32_t value = 0;
    g_byte_array_set_size(buffer, 0);
    if (qemu_plugin_read_register(handles[which], buffer))
        memcpy(&value, buffer->data, MIN(buffer->len, sizeof value));
    return value;
}

static bool guest_bytes(uint64_t address, void *data, size_t size)
{
    g_byte_array_set_size(buffer, 0);
    if (!qemu_plugin_read_memory_vaddr(address, buffer, size) || buffer->len < size)
        return false;
    memcpy(data, buffer->data, size);
    return true;
}

// A present segment.
static bool find_segment(uint16_t selector, struct segment *s)
{
    uint32_t d[2];
    const uint64_t table = selector & 4 ? ldt : gdt;
    if (!table || selector < 8 || !guest_bytes(table + (selector & ~7u), d, sizeof d) || !(d[1] & 0x8000) ||
        !(d[1] & 0x1000))
        return false;
    s->base = d[0] >> 16 | (d[1] & 0xff) << 16 | (d[1] & 0xff000000);
    s->limit = (d[0] & 0xffff) | (d[1] & 0xf0000);
    if (d[1] & 0x800000)
        s->limit = s->limit << 12 | 0xfff;
    s->type = d[1] >> 8;
    return true;
}

// Selector and IP of the code at a linear address, from the current CS.
static bool code_address(uint64_t pc, uint16_t *cs, uint16_t *ip)
{
    struct segment s;
    *cs = reg(CS);
    // Windows' code is in the LDT; real mode has other values in CS.
    if (!(*cs & 4) || !find_segment(*cs, &s) || !(s.type & 8) || pc < s.base || pc - s.base > s.limit)
        return false;
    *ip = pc - s.base;
    return true;
}

static void on_block(unsigned cpu, void *data)
{
    uint16_t cs, ip;
    (void)cpu;
    if (!ldt || !code_address((uint64_t)(uintptr_t)data, &cs, &ip))
        return;
    if (!kernel_started && !g_hash_table_contains(watched, GUINT_TO_POINTER((unsigned)cs << 16 | ip)) &&
        !kernel[cs >> 3])
    {
        kernel[cs >> 3] = true;
        fprintf(out, "K %04x\n", cs);
    }
    for (unsigned i = waiting_count; i-- > 0;)
    {
        const struct pending *p = &waiting[i];
        if (p->cs != cs || p->ip != ip)
            continue;
        const uint16_t sp = reg(ESP);
        if (p->ss != (uint16_t)reg(SS) || sp < p->sp) // InitTask leaves a word on the stack
            continue;
        fprintf(out, "R %u %04x %04x %04x %04x %04x %04x %04x\n", p->id, reg(EAX) & 0xffff, reg(EBX) & 0xffff,
                reg(ECX) & 0xffff, reg(EDX) & 0xffff, reg(DS), reg(ES), sp);
        memmove(&waiting[i], &waiting[i + 1], (--waiting_count - i) * sizeof waiting[0]);
        break;
    }
    const char *name = g_hash_table_lookup(watched, GUINT_TO_POINTER((unsigned)cs << 16 | ip));
    if (!name)
        return;
    kernel_started |= g_str_has_prefix(name, "start:");
    const bool from_kernel_only = g_hash_table_contains(only_from_kernel, name);
    uint16_t words[14] = {0};
    struct segment stack;
    const uint16_t ss = reg(SS), sp = reg(ESP);
    if (find_segment(ss, &stack))
        guest_bytes(stack.base + sp, words, sizeof words);
    if (from_kernel_only && !kernel[words[1] >> 3])
        return;
    const unsigned id = next_id++;
    fprintf(out, "C %u %s %04x %04x %04x %04x", id, name, ss, sp, words[1], words[0]);
    static const int shown[] = {EAX, EBX, ECX, EDX, ESI, EDI, EBP, DS, ES};
    for (unsigned i = 0; i < G_N_ELEMENTS(shown); ++i)
        fprintf(out, " %04x", reg(shown[i]) & 0xffff);
    for (unsigned i = 2; i < 14; ++i)
        fprintf(out, " %04x", words[i]);
    fputc('\n', out);
    const struct callback *callback = g_hash_table_lookup(callbacks, name);
    if (callback && words[3 + callback->word])
        g_hash_table_insert(watched, GUINT_TO_POINTER((unsigned)words[3 + callback->word] << 16 |
                                                      words[2 + callback->word]), (void *)callback->name);
    if (waiting_count == G_N_ELEMENTS(waiting))
        memmove(waiting, waiting + 1, --waiting_count * sizeof waiting[0]);
    waiting[waiting_count++] = (struct pending){id, words[1], words[0], ss, sp};
}

static guint access_hash(gconstpointer key)
{
    const struct access *a = key;
    return (a->cs * 31u + a->ip) * 31u + a->selector * 2u + a->store;
}
static gboolean access_equal(gconstpointer left, gconstpointer right) { return !memcmp(left, right, 12); }

static uint16_t word_at(const struct segment *s, uint32_t offset)
{
    uint16_t word = 0;
    if (offset < s->limit)
        guest_bytes(s->base + offset, &word, 2);
    return word;
}

// The parts of a local heap (layout: docs/KERNEL.md). Blocks form a list of
// headers at multiples of 4: previous (its low bits are flags), next. A movable
// block has its handle after the header, and the handle's entry points to the
// block's data. Makes the offset relative to the part it is in.
static char heap_kind(const struct segment *s, uint32_t *at)
{
    const uint32_t offset = *at;
    const uint16_t heap = word_at(s, 6);
    if (!heap || word_at(s, heap + 0x28) != 0x484c) // "LH"
        return 0;
    if (offset < 16)
        return 'I';
    if (offset >= heap && offset < heap + 0x2au)
    {
        *at -= heap;
        return 'H';
    }
    const uint16_t entry = ((offset - 2) & ~3u) + 2, block = word_at(s, entry);
    if (block > 6 && word_at(s, block - 2) == entry)
    {
        *at -= entry;
        return 'E';
    }
    for (uint32_t header = offset & ~3u, i = 0; i < 2 && header > heap; ++i, header -= 4)
    {
        const uint16_t previous = word_at(s, header) & ~3u, next = word_at(s, header + 2);
        if (previous && next && (word_at(s, next) & ~3u) == header && word_at(s, previous + 2) == header &&
            (i == 0 || (offset < header + 6 && word_at(s, word_at(s, header + 4)) == header + 6)))
        {
            *at -= header;
            return 'A';
        }
    }
    return 0;
}

static char block_kind(const struct segment *s, uint32_t *offset)
{
    uint16_t word = 0;
    // None of them is larger than 64 KB. The stack that the DPMI host uses for
    // interrupts is, and may begin where such a block happens to be.
    if (s->type & 8 || s->limit > 0xffff)
        return 0;
    if (s->limit >= 0xff && guest_bytes(s->base + 0xfa, &word, 2) && word == 0x4454)
        return 'T';
    if (s->limit >= 0x40 && guest_bytes(s->base, &word, 2) && word == 0x454e)
        return 'N';
    if (s->limit >= 0xff && word == 0x20cd)
        return 'P';
    return heap_kind(s, offset);
}

static void on_memory(unsigned cpu, qemu_plugin_meminfo_t info, uint64_t address, void *data)
{
    (void)cpu;
    struct access key = {0};
    if (!kernel_started || kernel[(reg(CS) & 0xffff) >> 3] || !code_address((uint64_t)(uintptr_t)data, &key.cs, &key.ip))
        return;
    // Which segment register was used: the first whose segment holds the
    // address. Segments overlap only where two selectors name one block.
    static const int order[] = {DS, SS, ES, CS};
    uint32_t offset = 0;
    for (unsigned i = 0; i < G_N_ELEMENTS(order); ++i)
    {
        struct segment s;
        const uint16_t selector = reg(order[i]);
        if (find_segment(selector, &s) && address >= s.base && address - s.base <= s.limit)
        {
            offset = address - s.base;
            key.selector = selector;
            key.kind = kernel[selector >> 3] ? (selector == (uint16_t)reg(SS) ? 'S' : 'K') : block_kind(&s, &offset);
            break;
        }
    }
    if (!key.kind)
        return;
    key.store = qemu_plugin_mem_is_store(info);
    struct access *a = g_hash_table_lookup(accesses, &key);
    if (!a)
    {
        a = g_memdup2(&key, sizeof key);
        a->low = a->high = offset;
        g_hash_table_add(accesses, a);
    }
    a->low = MIN(a->low, offset);
    a->high = MAX(a->high, offset);
    ++a->count;
}

static guint trap_hash(gconstpointer key)
{
    const struct trap *t = key;
    return ((t->cs * 31u + t->ip) * 31u + t->number) * 31u + t->ax;
}

static void on_trap(unsigned cpu, void *data)
{
    (void)cpu;
    struct trap key = {0};
    uint8_t code[2];
    if (!kernel_started || kernel[(reg(CS) & 0xffff) >> 3] || !code_address((uint64_t)(uintptr_t)data, &key.cs, &key.ip) ||
        !guest_bytes((uint64_t)(uintptr_t)data, code, sizeof code))
        return;
    key.opcode = code[0];
    if (code[0] == 0xcd)
    {
        key.number = code[1];
        key.ax = reg(EAX);
    }
    struct trap *t = g_hash_table_lookup(traps, &key);
    if (!t)
    {
        t = g_memdup2(&key, sizeof key);
        g_hash_table_add(traps, t);
    }
    ++t->count;
}

static bool is_trap(uint8_t opcode)
{
    return opcode == 0xcd || (opcode >= 0xe4 && opcode <= 0xe7) || (opcode >= 0xec && opcode <= 0xef) ||
           opcode == 0xfa || opcode == 0xfb || opcode == 0xf4;
}

static void on_translate(struct qemu_plugin_tb *tb, void *data)
{
    (void)data;
    qemu_plugin_register_vcpu_tb_exec_cb(tb, on_block, QEMU_PLUGIN_CB_R_REGS,
                                         (void *)(uintptr_t)qemu_plugin_tb_vaddr(tb));
    for (size_t i = 0; i < qemu_plugin_tb_n_insns(tb); ++i)
    {
        struct qemu_plugin_insn *insn = qemu_plugin_tb_get_insn(tb, i);
        qemu_plugin_register_vcpu_mem_cb(insn, on_memory, QEMU_PLUGIN_CB_R_REGS, QEMU_PLUGIN_MEM_RW,
                                         (void *)(uintptr_t)qemu_plugin_insn_vaddr(insn));
        uint8_t opcode = 0;
        if (qemu_plugin_insn_data(insn, &opcode, 1) == 1 && is_trap(opcode))
            qemu_plugin_register_vcpu_insn_exec_cb(insn, on_trap, QEMU_PLUGIN_CB_R_REGS,
                                                   (void *)(uintptr_t)qemu_plugin_insn_vaddr(insn));
    }
}

static void on_cpu(unsigned cpu, void *data)
{
    (void)cpu;
    (void)data;
    GArray *list = qemu_plugin_get_registers();
    for (unsigned i = 0; i < list->len; ++i)
    {
        const qemu_plugin_reg_descriptor *d = &g_array_index(list, qemu_plugin_reg_descriptor, i);
        for (int r = 0; r < REGISTERS; ++r)
            if (!found[r] && !strcmp(d->name, register_names[r]))
            {
                handles[r] = d->handle;
                found[r] = true;
            }
    }
    for (int r = 0; r < REGISTERS; ++r)
        if (!found[r])
            g_error("w31probe: QEMU has no register %s", register_names[r]);
    g_array_free(list, TRUE);
}

static void on_end(void *data)
{
    (void)data;
    GHashTableIter iter;
    gpointer key;
    g_hash_table_iter_init(&iter, accesses);
    while (g_hash_table_iter_next(&iter, &key, NULL))
    {
        const struct access *a = key;
        fprintf(out, "M %04x %04x %04x %c %c %" PRIu64 " %x %x\n", a->cs, a->ip, a->selector, a->kind, a->store ? 'w' : 'r', a->count, a->low, a->high);
    }
    g_hash_table_iter_init(&iter, traps);
    while (g_hash_table_iter_next(&iter, &key, NULL))
    {
        const struct trap *t = key;
        fprintf(out, "X %04x %04x %02x %02x %04x %" PRIu64 "\n", t->cs, t->ip, t->opcode, t->number, t->ax, t->count);
    }
    fclose(out);
}

static bool configure(const char *path)
{
    g_autofree char *text = NULL;
    if (!g_file_get_contents(path, &text, NULL, NULL))
        return false;
    g_auto(GStrv) lines = g_strsplit(text, "\n", -1);
    for (char **line = lines; *line; ++line)
    {
        unsigned a, b;
        char name[64];
        if (sscanf(*line, "L %x", &a) == 1)
            ldt = a;
        else if (sscanf(*line, "G %x", &a) == 1)
            gdt = a;
        else if (sscanf(*line, "K %x", &a) == 1)
            kernel[(a & 0xffff) >> 3] = true;
        else if (sscanf(*line, "W %x %x %63s", &a, &b, name) == 3 || sscanf(*line, "V %x %x %63s", &a, &b, name) == 3)
        {
            char *copy = g_strdup(name);
            g_hash_table_insert(watched, GUINT_TO_POINTER((a & 0xffff) << 16 | (b & 0xffff)), copy);
            if (**line == 'V')
                g_hash_table_add(only_from_kernel, copy);
        }
        else if (sscanf(*line, "P %63s %u", name, &a) == 2 && a < 11)
        {
            struct callback *c = g_new0(struct callback, 1);
            c->word = a;
            sscanf(*line, "P %*s %*u %63s", c->name);
            g_hash_table_insert(callbacks, g_strdup(name), c);
        }
        else if (**line)
            return false;
    }
    return ldt != 0;
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info, int argc, char **argv)
{
    const char *config = NULL, *log = NULL;
    (void)info;
    for (int i = 0; i < argc; ++i)
    {
        if (g_str_has_prefix(argv[i], "config="))
            config = argv[i] + strlen("config=");
        else if (g_str_has_prefix(argv[i], "log="))
            log = argv[i] + strlen("log=");
    }
    buffer = g_byte_array_new();
    watched = g_hash_table_new(NULL, NULL);
    only_from_kernel = g_hash_table_new(g_str_hash, g_str_equal);
    callbacks = g_hash_table_new(g_str_hash, g_str_equal);
    accesses = g_hash_table_new(access_hash, access_equal);
    traps = g_hash_table_new(trap_hash, access_equal);
    if (!config || !log || !configure(config) || !(out = fopen(log, "w")))
    {
        fprintf(stderr, "w31probe: needs config=FILE and log=FILE\n");
        return -1;
    }
    qemu_plugin_register_vcpu_init_cb(id, on_cpu, NULL);
    qemu_plugin_register_vcpu_tb_trans_cb(id, on_translate, NULL);
    qemu_plugin_register_atexit_cb(id, on_end, NULL);
    return 0;
}
