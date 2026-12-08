"""Generate a deterministic stereo reference for the 90 BPM MPC trace test."""
import argparse
import random
import struct
import wave

SAMPLE_RATE = 44100
BEAT_SAMPLES = 29400
BEATS = 16


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output")
    args = parser.parse_args()
    noise = random.Random(1701)
    pcm = bytearray()
    for index in range(BEAT_SAMPLES * BEATS):
        phase = index % BEAT_SAMPLES
        # Quiet, non-repeating material gives adjacent blocks distinct hashes.
        # A one-sample left marker at each beat gives an unambiguous WAV reference.
        left = 16384 if phase == 0 else noise.randrange(-512, 512)
        right = noise.randrange(-512, 512)
        pcm.extend(struct.pack("<hh", left, right))
    with wave.open(args.output, "wb") as wav:
        wav.setparams((2, 2, SAMPLE_RATE, 0, "NONE", "not compressed"))
        wav.writeframes(pcm)


if __name__ == "__main__":
    main()
