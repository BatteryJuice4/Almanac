#!/bin/sh
# Makes the music player's test files (tests/unit/test_media.c) in tests/data/media/: two
# seconds of 440 Hz on the left and 660 Hz on the right, as CBR and VBR MP3, Opus and WAV,
# with tags. Needs ffmpeg (with libmp3lame and libopus). The files are kept in the repo.
set -e
out=$(dirname "$0")/../tests/data/media
mkdir -p "$out"
tone="-f lavfi -i sine=frequency=440:sample_rate=44100:duration=2 -f lavfi -i sine=frequency=660:sample_rate=44100:duration=2 -filter_complex [0:a][1:a]join=inputs=2:channel_layout=stereo"
ffmpeg -v error -y $tone -metadata "title=Two Tones" -metadata "artist=Almanac Tests" -metadata album=Vectors -metadata track=3 -id3v2_version 3 -c:a libmp3lame -b:a 64k "$out/cbr.mp3"
ffmpeg -v error -y $tone -metadata "title=Two Tones" -metadata "artist=Almanac Tests" -metadata album=Vectors -metadata track=3 -id3v2_version 4 -c:a libmp3lame -q:a 6 "$out/vbr.mp3"
ffmpeg -v error -y $tone -metadata "title=Two Tones" -metadata "artist=Almanac Tests" -metadata album=Vectors -metadata track=3 -c:a libopus -b:a 32k "$out/tones.opus"
ffmpeg -v error -y -f lavfi -i sine=frequency=440:sample_rate=8000:duration=0.5 -ac 2 -c:a pcm_s16le "$out/tones.wav"
ls -l "$out"
