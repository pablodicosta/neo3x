// SPDX-License-Identifier: GPL-2.0-or-later
#include "host/sound.h"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include "cpu/bytes.h"
#include "sound/format.h"
#include "sound/player.h"
#include "sound/recorder.h"

namespace neo3x
{

namespace
{

constexpr unsigned FrameBytes = Player::Channels * sizeof(int16_t);

// PulseAudio's interface first, which PipeWire has, too: then its own service stands
// between neo3x and the sound cards. SDL's direct way to PipeWire has got stuck when
// the user chose another card, and all sound of the PC with it (docs/DRIVERS.md).
// $SDL_AUDIODRIVER wins.
bool StartAudio()
{
    SDL_SetHint(SDL_HINT_AUDIODRIVER, "pulseaudio,pipewire,alsa");
    return SDL_InitSubSystem(SDL_INIT_AUDIO) == 0;
}

class WaveFile
{
  public:
    explicit WaveFile(const std::string &path) : file(std::fopen(path.c_str(), "wb"), &std::fclose) {}
    bool IsOpen() const { return file != nullptr; }
    // The sizes at the beginning are right after each piece: neo3x may end at any time.
    void Add(const std::vector<int16_t> &frames)
    {
        written += uint32_t(frames.size() * sizeof(int16_t));
        std::array<uint8_t, 44> start = {};
        const auto name = [&](size_t at, std::string_view text) { std::memcpy(&start[at], text.data(), text.size()); };
        name(0, "RIFF");
        Store32(&start[4], uint32_t(start.size()) - 8 + written);
        name(8, "WAVEfmt ");
        Store32(&start[16], 16);
        Store16(&start[20], 1);
        Store16(&start[22], Player::Channels);
        Store32(&start[24], Player::Rate);
        Store32(&start[28], Player::Rate * FrameBytes);
        Store16(&start[32], FrameBytes);
        Store16(&start[34], 16);
        name(36, "data");
        Store32(&start[40], written);
        std::fseek(file.get(), 0, SEEK_SET);
        std::fwrite(start.data(), 1, start.size(), file.get());
        std::fseek(file.get(), 0, SEEK_END);
        std::fwrite(frames.data(), sizeof(int16_t), frames.size(), file.get());
        std::fflush(file.get());
    }

  private:
    std::unique_ptr<std::FILE, int (*)(std::FILE *)> file;
    uint32_t written = 0;
};

// In place of a sound card: takes the frames when they would be heard.
[[noreturn]] void TakeByTheClock(Player &player, WaveFile *file)
{
    constexpr auto Piece = std::chrono::milliseconds(10);
    std::vector<int16_t> frames(size_t(Player::Rate / 100) * Player::Channels);
    for (auto next = std::chrono::steady_clock::now();; next += Piece)
    {
        std::this_thread::sleep_until(next);
        player.Mix(frames.data(), frames.size() / Player::Channels);
        if (file)
            file->Add(frames);
    }
}

void Fill(void *player, uint8_t *bytes, int count)
{
    static_cast<Player *>(player)->Mix(reinterpret_cast<int16_t *>(bytes), size_t(count) / FrameBytes);
}

bool OpenDevice(Player &player)
{
    constexpr uint16_t FramesAtOnce = 512; // 12 ms
    SDL_AudioSpec wish = {};
    wish.freq = Player::Rate;
    wish.format = AUDIO_S16SYS;
    wish.channels = Player::Channels;
    wish.samples = FramesAtOnce;
    wish.callback = Fill;
    wish.userdata = &player;
    const SDL_AudioDeviceID device = !StartAudio() ? 0 : SDL_OpenAudioDevice(nullptr, 0, &wish, nullptr, 0);
    if (!device)
    {
        std::fprintf(stderr, "neo3x: there is no sound: %s\n", SDL_GetError());
        return false;
    }
    SDL_PauseAudioDevice(device, 0);
    return true;
}

} // namespace

bool StartSound(const std::shared_ptr<Player> &player, const std::string &path, bool silent)
{
    std::shared_ptr<WaveFile> file;
    if (!path.empty())
    {
        file = std::make_shared<WaveFile>(path);
        if (!file->IsOpen())
            return false;
    }
    std::thread([player, file, silent] {
        player->AwaitFirst();
        if (file || silent || !OpenDevice(*player))
            TakeByTheClock(*player, file.get());
        for (;;) // the device calls Fill for as long as neo3x runs
            std::this_thread::sleep_for(std::chrono::hours(1));
    }).detach();
    return true;
}

namespace
{

SDL_AudioSpec SpecOf(const SoundFormat &format)
{
    SDL_AudioSpec spec = {};
    spec.freq = int(format.rate);
    spec.format = format.bits == 8 ? AUDIO_U8 : AUDIO_S16LSB;
    spec.channels = uint8_t(format.channels);
    return spec;
}

// A sound file, in any format that a program wants
class SoundFile
{
  public:
    explicit SoundFile(const std::string &path)
    {
        uint8_t *read = nullptr;
        uint32_t length = 0;
        if (SDL_LoadWAV(path.c_str(), &spec, &read, &length))
            bytes.assign(read, read + length);
        SDL_FreeWAV(read);
    }
    bool IsRead() const { return !bytes.empty(); }
    std::vector<uint8_t> In(const SoundFormat &format) const
    {
        const SDL_AudioSpec to = SpecOf(format);
        SDL_AudioCVT change = {};
        if (SDL_BuildAudioCVT(&change, spec.format, spec.channels, spec.freq, to.format, to.channels, to.freq) <= 0)
            return bytes; // it has this format
        std::vector<uint8_t> changed(bytes.size() * size_t(change.len_mult));
        std::copy(bytes.begin(), bytes.end(), changed.begin());
        change.buf = changed.data();
        change.len = int(bytes.size());
        SDL_ConvertAudio(&change);
        changed.resize(size_t(change.len_cvt));
        return changed;
    }

  private:
    SDL_AudioSpec spec = {};
    std::vector<uint8_t> bytes;
};

// The sound, and silence behind it, as fast as it would be heard, until the program stops
void GiveByTheClock(Recorder &recorder, const Recorder::Order &order, const std::vector<uint8_t> &sound)
{
    const size_t frame = order.format.FrameBytes();
    const auto start = std::chrono::steady_clock::now();
    for (size_t given = 0; recorder.IsStill(order.number); std::this_thread::sleep_for(std::chrono::milliseconds(10)))
    {
        const std::chrono::duration<double> since = std::chrono::steady_clock::now() - start;
        std::vector<uint8_t> piece(size_t(since.count() * order.format.rate) * frame - given, order.format.bits == 8 ? 0x80 : 0);
        if (given < sound.size())
            std::copy_n(sound.begin() + ptrdiff_t(given), std::min(piece.size(), sound.size() - given), piece.begin());
        recorder.Give(piece.data(), piece.size());
        given += piece.size();
    }
}

void Hear(void *recorder, uint8_t *bytes, int count) { static_cast<Recorder *>(recorder)->Give(bytes, size_t(count)); }

SDL_AudioDeviceID OpenMicrophone(Recorder &recorder, const SoundFormat &format)
{
    SDL_AudioSpec wish = SpecOf(format);
    wish.samples = 512;
    wish.callback = Hear;
    wish.userdata = &recorder;
    const SDL_AudioDeviceID device = !StartAudio() ? 0 : SDL_OpenAudioDevice(nullptr, 1, &wish, nullptr, 0);
    if (device)
        SDL_PauseAudioDevice(device, 0);
    else
        std::fprintf(stderr, "neo3x: there is no microphone, so the recording is silent: %s\n", SDL_GetError());
    return device;
}

} // namespace

bool StartMicrophone(const std::shared_ptr<Recorder> &recorder, const std::string &path, bool silent, std::string &error)
{
    std::shared_ptr<SoundFile> file;
    if (!path.empty())
    {
        file = std::make_shared<SoundFile>(path);
        if (!file->IsRead())
        {
            error = SDL_GetError();
            return false;
        }
    }
    if (silent && !file)
        return true;
    std::thread([recorder, file] {
        for (Recorder::Order order;;)
        {
            order = recorder->AwaitAfter(order.number);
            if (!order.wanted)
                continue;
            const SDL_AudioDeviceID device = file ? 0 : OpenMicrophone(*recorder, order.format);
            if (!device)
                GiveByTheClock(*recorder, order, file ? file->In(order.format) : std::vector<uint8_t>());
            else
            {
                order = recorder->AwaitAfter(order.number);
                SDL_CloseAudioDevice(device);
                --order.number; // it is looked at again, if it is another start
            }
        }
    }).detach();
    return true;
}

} // namespace neo3x
