#!/bin/sh
# Generates the cockpit voice callouts (a build-time tool only; the clips are embedded in the game, so players need
# nothing installed). Re-run cmake after generating so the clips get embedded. The game applies an intercom filter.
#
#   tools/make_voice.sh [id ...]       every line, or only the ids named
#   SJ_VOICE_OUT=dir                   write somewhere else (to audition without touching assets/voice)
#
# Two engines:
#   - ElevenLabs, when an API key is in ELEVENLABS_API_KEY or ~/.config/JovianSkies/elevenlabs.key (kept outside the
#     repo). SJ_ELEVENLABS_VOICE picks the voice id, SJ_ELEVENLABS_MODEL the model.
#   - espeak-ng otherwise (sudo apt install espeak-ng). SJ_VOICE picks its voice. It ignores the cues and tempos.
# Each line has a delivery cue (an eleven_v4 audio tag in square brackets: it directs the reading and isn't spoken) and a
# tempo: eleven_v4 has no speed setting, so tools/voice_tidy.py speeds the clip up without changing its pitch.
# The game reads 16-bit PCM WAV at any sample rate, mono or stereo. ElevenLabs sends raw 16-bit PCM at 24 kHz, which
# this wraps in a WAV header.
set -eu
cd "$(dirname "$0")/.."
OUT="${SJ_VOICE_OUT:-assets/voice}"
KEY="${ELEVENLABS_API_KEY:-}"
KEYFILE="${XDG_CONFIG_HOME:-$HOME/.config}/JovianSkies/elevenlabs.key"
[ -z "$KEY" ] && [ -r "$KEYFILE" ] && KEY=$(tr -d " \n\r" < "$KEYFILE")
EL_VOICE="${SJ_ELEVENLABS_VOICE:-pFZP5JQG7iQjIQuC4Bku}"   # Lily: velvety, British (a pre-made voice: any plan)
EL_MODEL="${SJ_ELEVENLABS_MODEL:-eleven_v4}"
EL_RATE=24000
ONLY=" $* "

mkdir -p "$OUT"
if [ -n "$KEY" ]; then
    command -v curl >/dev/null && command -v python3 >/dev/null || { echo "ElevenLabs needs curl and python3"; exit 1; }
    echo "ElevenLabs, voice $EL_VOICE, model $EL_MODEL -> $OUT"
    tmp=$(mktemp)
    trap 'rm -f "$tmp"' EXIT
    speak() {   # id tempo cue text
        out="$OUT/$1.wav"
        # The request body is built by python so any text is escaped correctly. Stability high: level, consistent, unemotional callouts.
        body=$(python3 -c 'import json,sys; print(json.dumps({"text": sys.argv[1], "model_id": sys.argv[2],
            "voice_settings": {"stability": 0.8, "similarity_boost": 0.75}}))' "$3 $4" "$EL_MODEL")
        code=$(curl -sS -o "$tmp" -w "%{http_code}" -H "xi-api-key: $KEY" -H "Content-Type: application/json" -d "$body" \
            "https://api.elevenlabs.io/v1/text-to-speech/$EL_VOICE?output_format=pcm_$EL_RATE")
        if [ "$code" != 200 ]; then echo "ElevenLabs refused \"$1\" (HTTP $code): $(head -c 400 "$tmp")"; exit 1; fi
        python3 -c 'import sys, wave
pcm = open(sys.argv[1], "rb").read()
w = wave.open(sys.argv[2], "wb")
w.setnchannels(1); w.setsampwidth(2); w.setframerate(int(sys.argv[3])); w.writeframes(pcm); w.close()' "$tmp" "$out" "$EL_RATE"
        python3 tools/voice_tidy.py --tempo "$2" "$out"   # speed, trimmed silences, same peak level for every clip
    }
else
    command -v espeak-ng >/dev/null || { echo "Put an ElevenLabs API key in $KEYFILE, or install espeak-ng (sudo apt install espeak-ng)"; exit 1; }
    VOICE="${SJ_VOICE:-en-us+f3}"
    echo "espeak-ng, voice $VOICE (put an ElevenLabs API key in $KEYFILE to use ElevenLabs)"
    # -s 188: brisk cockpit-callout pace (25% faster than espeak's default 150). -a 100: headroom (louder settings clip and garble).
    speak() { espeak-ng -v "$VOICE" -s 188 -p 52 -a 100 -g 1 -w "$OUT/$1.wav" "$4"; }
fi
# say <id> <tempo> <cue> <text>
say() {
    [ "$ONLY" = "  " ] || case "$ONLY" in *" $1 "*) ;; *) return 0 ;; esac
    speak "$@"
    echo "  $1 x$2 $3 $4"
}

# Cues are kept soft: a calm, professional voice that is quicker and firmer as things matter more, never dramatic.
# Combat: attentive and quick.
say target_detected     1.15 "[attentive, even]"                          "Target detected."
say target_acquired     1.20 "[attentive, responsive, slightly brisk]"   "Target acquired."
say target_destroyed    1.15 "[even, crisp]"              "Target destroyed."
say incoming_fire       1.20 "[composed, a little urgent]"                  "Incoming fire."
say drones_inbound      1.20 "[attentive, composed]"                         "Drones inbound."
say friendly_fire       1.20 "[firm, composed]"                   "Check fire. Friendly."
say coilgun_empty       1.20 "[matter-of-fact]"                 "Coilgun empty."
say drone_level_up      1.10 "[measured, even]"                     "Caution. Drone threat increasing."
# Damage and systems: warnings firm, criticals composed and a little urgent.
say hull_damage         1.20 "[composed, a little urgent]"                       "Hull damage."
say hull_critical       1.15 "[composed, a little urgent, calm voice]" "Warning. Hull critical."
say heat_warning        1.15 "[even, firm]"                       "Heat warning."
say heat_critical       1.15 "[composed, a little urgent, calm voice]" "Warning. Heat critical."
say propellant_low      1.15 "[even, firm]"                       "Propellant low."
say propellant_critical 1.15 "[composed, a little urgent, calm voice]" "Warning. Propellant critical."
say altitude_warning    1.20 "[composed, insistent]"              "Altitude. Altitude."
say off_course          1.15 "[even, firm]"                       "Heading off course."   # "Off course" alone sounds like "of course" in a British accent
say ship_destroyed      1.05 "[steady, even]"                         "Ship destroyed."
# Routine: matter of fact, unhurried.
say radiators_deployed  1.15 "[matter-of-fact]"                        "Radiators deployed."
say radiators_stowed    1.15 "[matter-of-fact]"                        "Radiators stowed."
say autopilot_on        1.10 "[calm, matter-of-fact]"                  "Autopilot engaged."
say autopilot_off       1.00 "[calm, relaxed, unhurried]" "Autopilot disengaged. You have control."
# Resupply.
say fuel_linked         1.15 "[calm, matter-of-fact]"                  "Resupply line connected."
say tanks_full          1.15 "[calm, matter-of-fact]"                  "Resupply complete."
say fuel_line_broken    1.15 "[even, firm]"                            "Resupply line broken."
# Network.
say pilot_joined        1.15 "[matter-of-fact]"              "Pilot joined."
say pilot_left          1.15 "[matter-of-fact]"                        "Pilot left."
say connected           1.10 "[calm, matter-of-fact]"                  "Connection established."
say connection_lost     1.15 "[even, matter-of-fact]"                       "Connection lost."
echo "Wrote $OUT/*.wav. Re-run cmake so the clips get embedded."
