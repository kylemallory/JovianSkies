#!/bin/sh
# Generates sound effects with ElevenLabs (a build-time tool; the results would be embedded in the game).
# Space is silent: every sound is what the pilot hears through the ship's structure, so the prompts say so.
#
#   tools/make_sfx.sh [out-dir]        (default assets/sfx)
#
# Needs an ElevenLabs API key in ELEVENLABS_API_KEY or ~/.config/JovianSkies/elevenlabs.key (outside the repo).
# Output: 16-bit PCM WAV, mono, 24 kHz (what the game's loader reads), trimmed and levelled by tools/voice_tidy.py.
# Loops (drive, RCS, servo) are generated as seamless loops and not trimmed.
set -eu
cd "$(dirname "$0")/.."
OUT="${1:-assets/sfx}"
KEY="${ELEVENLABS_API_KEY:-}"
KEYFILE="${XDG_CONFIG_HOME:-$HOME/.config}/JovianSkies/elevenlabs.key"
[ -z "$KEY" ] && [ -r "$KEYFILE" ] && KEY=$(tr -d " \n\r" < "$KEYFILE")
[ -n "$KEY" ] || { echo "Put an ElevenLabs API key in $KEYFILE"; exit 1; }
command -v curl >/dev/null && command -v python3 >/dev/null || { echo "needs curl and python3"; exit 1; }
RATE=24000
mkdir -p "$OUT"
tmp=$(mktemp)
trap 'rm -f "$tmp"' EXIT

# fx <name> <seconds> <loop: 0|1> <prompt>
fx() {
    body=$(python3 -c 'import json,sys; print(json.dumps({"text": sys.argv[1], "duration_seconds": float(sys.argv[2]),
        "prompt_influence": 0.6, "loop": sys.argv[3] == "1"}))' "$4" "$2" "$3")
    code=$(curl -sS -o "$tmp" -w "%{http_code}" -H "xi-api-key: $KEY" -H "Content-Type: application/json" -d "$body" \
        "https://api.elevenlabs.io/v1/sound-generation?output_format=pcm_$RATE")
    if [ "$code" != 200 ]; then echo "ElevenLabs refused \"$1\" (HTTP $code): $(head -c 400 "$tmp")"; exit 1; fi
    python3 -c 'import sys, wave
w = wave.open(sys.argv[2], "wb")
w.setnchannels(1); w.setsampwidth(2); w.setframerate(int(sys.argv[3])); w.writeframes(open(sys.argv[1], "rb").read()); w.close()' \
        "$tmp" "$OUT/$1.wav" "$RATE"
    [ "$3" = 1 ] || python3 tools/voice_tidy.py "$OUT/$1.wav"
    echo "  $1 (${2} s$( [ "$3" = 1 ] && echo ", loop"))"
}

# One-shots
fx coilgun      1.5 0 "Electromagnetic coilgun firing inside a spacecraft, heard through the hull: a sharp capacitor discharge crack and a deep metallic thump, short ringing tail, no air whoosh"
fx plasma_shot  0.6 0 "Plasma cannon pulse heard from inside a spacecraft cockpit: a short electric zap with a low thud through the structure, muffled, no explosion"
fx hit          0.6 0 "Confirmation tone of a hit in a spaceship cockpit: a short muted electronic tick with a soft low thump, clean, not musical"
fx impact_slug  1.2 0 "A heavy metal projectile striking a spacecraft hull, heard from inside: a loud deep metallic clang with structural groan and rattle, short"
fx impact_plasma 1.0 0 "Plasma bolt striking a spacecraft's hull, heard from inside: crackling electrical discharge sizzling across metal, short sharp onset"
fx explosion    2.5 0 "A spacecraft exploding nearby, heard only through the structure of your own ship: a deep muffled concussion and a long low rumble, debris pinging the hull, no air blast"
fx spawn        1.5 0 "Spacecraft systems powering up in a cockpit: rising electrical hum and relays clicking on, a short confident chime-free startup"
fx warning      0.8 0 "Cockpit master caution alert in a military spacecraft: two short clean electronic beeps, urgent but not shrill"
# Loops (the game sets their level and pitch)
fx drive_loop   4.0 1 "Fusion rocket engine running, heard inside the spacecraft through the structure: deep steady low rumble and vibration, constant, no rising or falling"
fx rcs_loop     3.0 1 "Small spacecraft thruster jets firing, heard through the hull from inside: steady hiss with slight sputter, constant"
fx servo_loop   3.0 1 "Electric servo motors turning a cockpit gimbal: smooth mid-pitch whirring motor hum, constant"
echo "Wrote $OUT/*.wav"
