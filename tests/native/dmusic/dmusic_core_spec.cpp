// SPDX-License-Identifier: LGPL-2.1-or-later
#include "dmusic_core.hpp"
#include "coreaudio/dlssynth_midi.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

void requireCheck(bool cond, const char* expr, int line) {
  if (!cond) {
    std::fprintf(stderr, "[dmusic-core-spec] FAIL line %d: %s\n", line, expr);
    std::exit(1);
  }
}

#define DXCA_REQUIRE(expr) requireCheck(static_cast<bool>(expr), #expr, __LINE__)

using namespace dxca::dmusic;

void appendU16Le(std::vector<uint8_t>& buf, uint16_t v) {
  buf.push_back(static_cast<uint8_t>(v & 0xFFu));
  buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
}

void appendU32Le(std::vector<uint8_t>& buf, uint32_t v) {
  buf.push_back(static_cast<uint8_t>(v & 0xFFu));
  buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
  buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
  buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
}

void testSmfParsingAndTimelinePlayer() {
  // Format 0 SMF: 1 track, ppq=480, tempo=120 BPM (500000 us), NoteOn @ 0, NoteOff @ 480.
  const std::
      vector<uint8_t>
          smf =
              {
                  'M',  'T',  'h',  'd',  0,    0,    0,    6,    0,    0,
                  0,    1,    0x01, 0xE0, 'M',  'T',  'r',  'k',  0,    0,
                  0,    20,   0x00, 0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20,  // Set tempo 500000 us
                  0x00, 0x90, 0x3C, 0x64,                                // NoteOn C4
                  0x83, 0x60, 0x80, 0x3C, 0x00,                          // dt=480 NoteOff C4
                  0x00, 0xFF, 0x2F, 0x00,                                // End of track
  };

  DmusSegmentData seg{};
  DXCA_REQUIRE(parseSegmentContent(smf, seg));
  DXCA_REQUIRE(seg.kind == SegmentKind::Smf);
  DXCA_REQUIRE(seg.midiEvents.size() == 2u);
  DXCA_REQUIRE(seg.midiEvents[0].timeUs == 0ull && seg.midiEvents[0].shortMsg == 0x00643C90u);
  DXCA_REQUIRE(seg.midiEvents[1].timeUs == 500000ull && seg.midiEvents[1].shortMsg == 0x00003C80u);
  DXCA_REQUIRE(seg.durationUs == 500000ull);

  DmusTimelinePlayer player;
  player.load(&seg, 1u);  // play twice (initial + 1 repeat)
  std::vector<uint32_t> msgs;
  auto emit = [&](const DmusMidiEvent& ev) { msgs.push_back(ev.shortMsg); };

  player.advanceTo(250000ull, emit);
  DXCA_REQUIRE(msgs.size() == 1u && !player.isFinished());
  player.advanceTo(600000ull, emit);  // completes pass 0 (500ms) -> wraps to 100ms in repeat 1
  DXCA_REQUIRE(msgs.size() == 3u && player.completedRepeats() == 1u && !player.isFinished());
  // Monotonic 2ms tick regression: must NOT re-emit events or prematurely exhaust repeats.
  player.advanceTo(602000ull, emit);
  DXCA_REQUIRE(msgs.size() == 3u && player.completedRepeats() == 1u && !player.isFinished());
  player.advanceTo(1100000ull, emit);  // finishes repeat 1 (total 1100ms >= 2 * 500ms)
  DXCA_REQUIRE(msgs.size() == 4u && player.isFinished());
}

void testRiffDmsgWaveDlsAndConversions() {
  // 1. RIFF DMSG with segh (repeats=2, len=1536) + seqt 12-byte event.
  std::vector<uint8_t> dmsg;
  dmsg.insert(dmsg.end(), {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'D', 'M', 'S', 'G'});
  dmsg.insert(dmsg.end(), {'s', 'e', 'g', 'h'});
  appendU32Le(dmsg, 16u);
  appendU32Le(dmsg, 2u);     // repeats
  appendU32Le(dmsg, 1536u);  // lengthMusicTime (2 beats)
  appendU32Le(dmsg, 0u);
  appendU32Le(dmsg, 0u);

  dmsg.insert(dmsg.end(), {'s', 'e', 'q', 't'});
  appendU32Le(dmsg, 16u);
  appendU32Le(dmsg, 12u);   // itemSize
  appendU32Le(dmsg, 768u);  // mtTime = 1 beat = 500ms @ 120 BPM
  appendU32Le(dmsg, 240u);  // dur
  dmsg.push_back(0x91u);
  dmsg.push_back(0x40u);
  dmsg.push_back(0x50u);
  dmsg.push_back(0x00u);
  const uint32_t riffLen = static_cast<uint32_t>(dmsg.size() - 8u);
  std::memcpy(dmsg.data() + 4u, &riffLen, 4u);

  DmusSegmentData dmsgSeg{};
  DXCA_REQUIRE(parseSegmentContent(dmsg, dmsgSeg));
  DXCA_REQUIRE(dmsgSeg.kind == SegmentKind::RiffDmsg && dmsgSeg.repeats == 2u);
  DXCA_REQUIRE(dmsgSeg.midiEvents.size() == 1u && dmsgSeg.midiEvents[0].timeUs == 500000ull);
  DXCA_REQUIRE(dmsgSeg.durationUs == 1000000ull);

  // 1b. Real DirectMusic .sgt layout: LIST 'trkl' -> RIFF 'DMTK' -> LIST 'seqt' -> 'evtl' (20B DMUS_IO_SEQ_ITEM).
  std::vector<uint8_t> evtl;
  evtl.insert(evtl.end(), {'e', 'v', 't', 'l'});
  appendU32Le(evtl, 24u);  // itemSize(4) + 20B DMUS_IO_SEQ_ITEM
  appendU32Le(evtl, 20u);
  appendU32Le(evtl, 768u);  // mtTime = 768 (0.5s at 120 BPM)
  appendU32Le(evtl, 384u);  // mtDuration = 384 (0.25s)
  appendU32Le(evtl, 3u);    // dwPChannel = 3
  appendU16Le(evtl, 0u);    // nOffset
  evtl.push_back(0x90u);    // bStatus (Note On)
  evtl.push_back(64u);      // bByte1 (pitch)
  evtl.push_back(110u);     // bByte2 (velocity)
  evtl.insert(evtl.end(), {0u, 0u, 0u});

  std::vector<uint8_t> seqtList;
  seqtList.insert(seqtList.end(), {'L', 'I', 'S', 'T'});
  appendU32Le(seqtList, static_cast<uint32_t>(4u + evtl.size()));
  seqtList.insert(seqtList.end(), {'s', 'e', 'q', 't'});
  seqtList.insert(seqtList.end(), evtl.begin(), evtl.end());

  std::vector<uint8_t> dmtk;
  dmtk.insert(dmtk.end(), {'R', 'I', 'F', 'F'});
  appendU32Le(dmtk, static_cast<uint32_t>(4u + seqtList.size()));
  dmtk.insert(dmtk.end(), {'D', 'M', 'T', 'K'});
  dmtk.insert(dmtk.end(), seqtList.begin(), seqtList.end());

  std::vector<uint8_t> trkl;
  trkl.insert(trkl.end(), {'L', 'I', 'S', 'T'});
  appendU32Le(trkl, static_cast<uint32_t>(4u + dmtk.size()));
  trkl.insert(trkl.end(), {'t', 'r', 'k', 'l'});
  trkl.insert(trkl.end(), dmtk.begin(), dmtk.end());

  std::vector<uint8_t> realSgt;
  realSgt.insert(realSgt.end(), {'R', 'I', 'F', 'F'});
  appendU32Le(realSgt, static_cast<uint32_t>(4u + trkl.size()));
  realSgt.insert(realSgt.end(), {'D', 'M', 'S', 'G'});
  realSgt.insert(realSgt.end(), trkl.begin(), trkl.end());

  DmusSegmentData realSgtOut{};
  DXCA_REQUIRE(parseSegmentContent(realSgt, realSgtOut));
  DXCA_REQUIRE(realSgtOut.midiEvents.size() == 2u);
  DXCA_REQUIRE((realSgtOut.midiEvents[0].shortMsg & 0xFFu) == 0x93u);
  DXCA_REQUIRE((realSgtOut.midiEvents[1].shortMsg & 0xFFu) == 0x83u);
  DXCA_REQUIRE(realSgtOut.midiEvents[1].musicTime == 768 + 384);

  // 2. RIFF WAVE.
  std::vector<uint8_t> wav;
  wav.insert(wav.end(), {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E'});
  wav.insert(wav.end(), {'f', 'm', 't', ' '});
  appendU32Le(wav, 16u);
  appendU16Le(wav, 1u);
  appendU16Le(wav, 2u);
  appendU32Le(wav, 48000u);
  appendU32Le(wav, 192000u);
  appendU16Le(wav, 4u);
  appendU16Le(wav, 16u);
  wav.insert(wav.end(), {'d', 'a', 't', 'a'});
  appendU32Le(wav, 4800u * 4u);
  wav.resize(wav.size() + 4800u * 4u, 0u);
  const uint32_t wavRiff = static_cast<uint32_t>(wav.size() - 8u);
  std::memcpy(wav.data() + 4u, &wavRiff, 4u);

  DmusSegmentData wavSeg{};
  DXCA_REQUIRE(parseSegmentContent(wav, wavSeg));
  DXCA_REQUIRE(wavSeg.kind == SegmentKind::RiffWave && wavSeg.waveChannels == 2u &&
               wavSeg.waveSampleRate == 48000u && wavSeg.durationUs == 100000ull);

  // 3. RIFF DLS bank parsing + DlsSynthMidi validation bounds.
  std::vector<uint8_t> dls = {'R', 'I', 'F', 'F', 16, 0, 0, 0, 'D', 'L', 'S', ' ',
                              'c', 'o', 'l', 'h', 4,  0, 0, 0, 5,   0,   0,   0};
  DmusSegmentData dlsSeg{};
  DXCA_REQUIRE(parseSegmentContent(dls, dlsSeg));
  DXCA_REQUIRE(dlsSeg.kind == SegmentKind::RiffDls && dlsSeg.dlsInstruments == 5u);

  dxca::coreaudio::DlsSynthMidi synth;
  const uint8_t badBank[] = {'N', 'O', 'P', 'E', 0, 0, 0, 0, 0, 0, 0, 0};
  DXCA_REQUIRE(!synth.loadSoundBankMemory(badBank, sizeof(badBank)));

  // 4. Time & volume math.
  DXCA_REQUIRE(musicTimeToMicros(768, 120.0) == 500000ull);
  DXCA_REQUIRE(microsToMusicTime(500000, 120.0) == 768);
  DXCA_REQUIRE(std::fabs(dmusAttenuationMbToLinear(-600) - 0.5f) < 0.02f);
  DXCA_REQUIRE(dmusAttenuationMbToWinmmVol(0) == 0xFFFFFFFFu);

  // 5. Fuzz / truncation safety.
  for (uint32_t seed = 1u; seed <= 64u; ++seed) {
    std::vector<uint8_t> junk((seed * 17u) % 200u, static_cast<uint8_t>(seed));
    if (junk.size() >= 4u) {
      std::memcpy(junk.data(), (seed & 1u) ? "MThd" : "RIFF", 4u);
    }
    DmusSegmentData junkOut{};
    (void)parseSegmentContent(junk, junkOut);
  }
}

}  // namespace

int main() {
  testSmfParsingAndTimelinePlayer();
  testRiffDmsgWaveDlsAndConversions();
  std::printf("[dmusic-core-spec] PASS\n");
  return 0;
}
