// SPDX-License-Identifier: GPL-2.0-or-later
// The player, the synthesizer and the recorder, without Windows.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>
#include "check.h"
#include "cpu/bytes.h"
#include "dos/disk.h"
#include "sound/format.h"
#include "sound/player.h"
#include "sound/recorder.h"

using neo3x::Player;
using neo3x::Recorder;

namespace
{

// The left channel of the next frames
std::vector<int> Heard(Player &player, size_t count)
{
    std::vector<int16_t> frames(count * Player::Channels);
    player.Mix(frames.data(), count);
    std::vector<int> left(count);
    for (size_t i = 0; i < count; ++i)
        left[i] = frames[i * Player::Channels];
    return left;
}

Player::Block BlockOf(uint8_t first, size_t count)
{
    Player::Block block;
    for (size_t i = 0; i < count; ++i)
        block.data.push_back(uint8_t(first + i));
    return block;
}

constexpr int Sample(int byte) { return (byte - 128) * 256; }

// How often a wave begins in a second
int PitchOf(Player &player)
{
    const std::vector<int> left = Heard(player, Player::Rate);
    int count = 0;
    for (size_t i = 1; i < left.size(); ++i)
        count += left[i - 1] <= 0 && left[i] > 0;
    return count;
}

void BlocksFollowWithoutAGap()
{
    Player player;
    player.Open({44100, 1, 8});
    player.Add(BlockOf(130, 3));
    player.Add(BlockOf(140, 2));
    const std::vector<int> left = Heard(player, 7);
    const std::vector<int> expected = {Sample(130), Sample(131), Sample(132), Sample(140), Sample(141), 0, 0};
    CHECK(left == expected);
}

void ASlowerSoundKeepsItsSamples()
{
    Player player;
    player.Open({11025, 1, 8});
    player.Add(BlockOf(130, 3));
    const std::vector<int> left = Heard(player, 12);
    EQUAL(left[0], Sample(130));
    EQUAL(left[2], (Sample(130) + Sample(131)) / 2);
    EQUAL(left[4], Sample(131));
    EQUAL(left[8], Sample(132));
}

void ABlockIsFinishedWhenItHasBeenHeard()
{
    Player player;
    int told = 0;
    player.Notify([&] { ++told; });
    player.Open({44100, 1, 8});
    player.Add(BlockOf(130, 40));
    player.Add(BlockOf(140, 40));
    Heard(player, 60);
    EQUAL(player.TakeFinished(), 0u);
    Heard(player, 60);
    EQUAL(player.TakeFinished(), 1u);
    EQUAL(told, 1);
    Heard(player, 60);
    EQUAL(player.TakeFinished(), 1u);
    EQUAL(player.TakeFinished(), 0u);
    EQUAL(player.Position(), 80u);
}

void ALoopIsPlayedAsOftenAsItSays()
{
    Player player;
    player.Open({44100, 1, 8});
    Player::Block first = BlockOf(130, 2), second = BlockOf(140, 1);
    first.begins_loop = second.ends_loop = true;
    first.times = 3;
    player.Add(first);
    player.Add(second);
    player.Add(BlockOf(150, 1));
    const int a = Sample(130), b = Sample(131), c = Sample(140);
    const std::vector<int> expected = {a, b, c, a, b, c, a, b, c, Sample(150), 0};
    CHECK(Heard(player, 11) == expected);
    Heard(player, 1);
    EQUAL(player.TakeFinished(), 3u);
}

void ABrokenLoopEndsAfterThisTime()
{
    Player player;
    player.Open({44100, 1, 8});
    Player::Block block = BlockOf(130, 4);
    block.begins_loop = block.ends_loop = true;
    block.times = 1000;
    player.Add(block);
    Heard(player, 5);
    player.BreakLoop();
    const std::vector<int> left = Heard(player, 5);
    EQUAL(left[2], Sample(133));
    EQUAL(left[3], 0);
}

void PauseAndReset()
{
    Player player;
    player.Open({44100, 1, 8});
    player.Add(BlockOf(130, 4));
    player.Pause(true);
    EQUAL(Heard(player, 2)[1], 0);
    EQUAL(player.Position(), 0u);
    player.Pause(false);
    EQUAL(Heard(player, 1)[0], Sample(130));
    player.Reset();
    EQUAL(Heard(player, 1)[0], 0);
    EQUAL(player.TakeFinished(), 0u);
    EQUAL(player.Position(), 0u);
}

void SixteenBitsAndTwoChannels()
{
    Player player;
    player.Open({44100, 2, 16});
    Player::Block block;
    block.data = {0x34, 0x12, 0x00, 0x80};
    player.Add(block);
    std::vector<int16_t> frame(2);
    player.Mix(frame.data(), 1);
    EQUAL(frame[0], 0x1234);
    EQUAL(frame[1], -0x8000);
}

// Programs set it before they open the device, or while others play.
void TheVolumeStaysWhenTheDeviceIsOpened()
{
    Player player;
    player.SetVolume(0x8000, 0x4000);
    player.Open({44100, 1, 8});
    player.Add(BlockOf(192, 1));
    std::vector<int16_t> frame(Player::Channels);
    player.Mix(frame.data(), 1);
    EQUAL(frame[0], Sample(192) / 2);
    EQUAL(frame[1], Sample(192) / 4);
}

// Sector n of this CD has n on the left and -n on the right.
bool NumberedSector(uint32_t sector, uint8_t *at)
{
    for (unsigned i = 0; i < neo3x::CdTrack::SectorBytes / 4; ++i)
    {
        neo3x::Store16(at + size_t(i) * 4, uint16_t(sector));
        neo3x::Store16(at + size_t(i) * 4 + 2, uint16_t(-int(sector)));
    }
    return true;
}

void ACdPlaysFromHereToThere()
{
    constexpr size_t Sector = neo3x::CdTrack::SectorBytes / 4;
    Player player;
    player.cd.Play(10, 12, NumberedSector);
    CHECK(player.cd.Now().playing);
    std::vector<int> left = Heard(player, Sector);
    EQUAL(left[0], 10);
    EQUAL(left[Sector - 1], 10);
    EQUAL(player.cd.Now().position, 11u);
    left = Heard(player, Sector + 5);
    EQUAL(left[Sector - 1], 11);
    EQUAL(left[Sector], 0); // and then nothing
    CHECK(!player.cd.Now().playing && !player.cd.Now().paused);
    CHECK(!player.cd.Resume());
}

void ACdWaitsAndGoesOn()
{
    Player player;
    player.cd.Play(100, 200, NumberedSector);
    Heard(player, 600);
    player.cd.Stop();
    EQUAL(Heard(player, 100)[50], 0);
    CHECK(player.cd.Now().paused);
    EQUAL(player.cd.Now().position, 101u);
    CHECK(player.cd.Resume());
    EQUAL(Heard(player, 100)[50], 101);
    player.cd.Stop();
    player.cd.Stop(); // now it forgets
    CHECK(!player.cd.Resume());
    player.cd.Play(5, 5, NumberedSector); // only goes there
    CHECK(!player.cd.Now().playing);
    EQUAL(player.cd.Now().position, 5u);
}

void ACdHasItsOwnLoudnessAndEndsWhenItIsTakenOut()
{
    Player player;
    bool is_in = true;
    player.cd.SetVolume({0, 0xff});
    player.cd.Play(200, 300, [&](uint32_t sector, uint8_t *at) { return is_in && NumberedSector(sector, at); });
    std::vector<int16_t> frames(20);
    player.Mix(frames.data(), 10);
    EQUAL(frames[0], 0);
    EQUAL(frames[1], -200);
    is_in = false;
    Heard(player, 1000);
    CHECK(!player.cd.Now().playing);
}

void NotesHaveTheirPitch()
{
    Player player;
    player.BeginMidi();
    player.PlayMidi(0x0000'10c0); // an organ, which holds its notes
    player.PlayMidi(0x007f'4590); // A, 440 Hz
    CHECK(std::abs(PitchOf(player) - 440) <= 1);
    player.PlayMidi(0x0000'4580);
    Heard(player, Player::Rate);
    EQUAL(PitchOf(player), 0);
    player.PlayMidi(0x007f'5190); // an octave higher
    CHECK(std::abs(PitchOf(player) - 880) <= 1);
    player.EndMidi();
    Heard(player, Player::Rate);
    EQUAL(PitchOf(player), 0);
}

// On channel 16 the MIDI Mapper sends the drums of a simple tune; in General MIDI it is one like others.
void DrumsAreOnTenOrSixteen()
{
    for (const bool general : {false, true})
    {
        Player player;
        player.BeginMidi();
        if (general)
            player.PlayMidi(0x0001'4590); // a note on channel 1
        Heard(player, 1);
        player.PlayMidi(0x0000'78b0); // and its end
        player.PlayMidi(0x0000'10cf);
        player.PlayMidi(0x007f'459f); // key 69: a drum for 0.13 s, or the note A, which holds
        Heard(player, Player::Rate);
        EQUAL(PitchOf(player) > 400, general);
    }
}

void TheSpeakerBeeps()
{
    Player player;
    player.Beep();
    const int count = PitchOf(player); // of 0.1 seconds
    CHECK(count >= 74 && count <= 75);
}

void TheRecorderHearsOnlyWhileItIsStarted()
{
    Recorder recorder;
    const std::vector<uint8_t> sound = {1, 2, 3};
    recorder.Give(sound.data(), sound.size());
    EQUAL(recorder.Take().size(), 0u);
    recorder.Start({22050, 1, 8});
    const Recorder::Order order = recorder.AwaitAfter(0);
    CHECK(order.wanted);
    EQUAL(order.format.rate, 22050u);
    recorder.Give(sound.data(), sound.size());
    CHECK(recorder.Take() == sound);
    CHECK(recorder.IsStill(order.number));
    recorder.Stop();
    CHECK(!recorder.IsStill(order.number));
    CHECK(!recorder.AwaitAfter(order.number).wanted);
}

const Test tests[] = {
    {"blocks", BlocksFollowWithoutAGap},
    {"rate", ASlowerSoundKeepsItsSamples},
    {"finished", ABlockIsFinishedWhenItHasBeenHeard},
    {"loop", ALoopIsPlayedAsOftenAsItSays},
    {"broken_loop", ABrokenLoopEndsAfterThisTime},
    {"pause", PauseAndReset},
    {"stereo", SixteenBitsAndTwoChannels},
    {"volume", TheVolumeStaysWhenTheDeviceIsOpened},
    {"cd", ACdPlaysFromHereToThere},
    {"cd_waits", ACdWaitsAndGoesOn},
    {"cd_loudness", ACdHasItsOwnLoudnessAndEndsWhenItIsTakenOut},
    {"notes", NotesHaveTheirPitch},
    {"drums", DrumsAreOnTenOrSixteen},
    {"speaker", TheSpeakerBeeps},
    {"recorder", TheRecorderHearsOnlyWhileItIsStarted},
};

} // namespace

int main(int argc, char **argv) { return RunTests(tests, argc > 1 ? argv[1] : nullptr); }
