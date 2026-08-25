"""
Smart Wheelchair - AI Voice Control Backend
----------------------------------------------
Backend for the mobile app's "APP" control mode. The app records a short
voice clip when the user taps the mic button, uploads it here, and this
service transcribes it with speech recognition, extracts the intended
movement command, and forwards it to the wheelchair over Bluetooth serial
using the same protocol the firmware and headset unit use.

Since the chair uses mecanum wheels, the full command set is available
here (unlike the headband, which only sends forward/back/rotate) -
including sideways strafing.

This only drives the chair when its physical mode switch is set to APP -
the firmware ignores serial input in the other two modes.

Requirements: flask, SpeechRecognition, pyserial
    pip install flask SpeechRecognition pyserial

Run:
    python voice_control_server.py --port /dev/ttyUSB0

Endpoints:
    POST /voice-command   multipart/form-data, field "audio" (wav clip)
                           -> transcribes, parses intent, sends to chair
    POST /move/<direction> manual fallback (same as voice, no audio needed)
    GET  /status
"""

import argparse
import threading
import time

import serial
import speech_recognition as sr
from flask import Flask, jsonify, request

app = Flask(__name__)
ser_lock = threading.Lock()
arduino: serial.Serial | None = None
recognizer = sr.Recognizer()

DIRECTION_TO_COMMAND = {
    'forward': 'F',
    'backward': 'B',
    'strafe_left': 'L',
    'strafe_right': 'R',
    'rotate_left': 'Q',
    'rotate_right': 'E',
    'stop': 'S',
}

# Maps recognized speech phrases to a direction. Kept as simple keyword
# matching rather than a full NLU model, since the vocabulary here is
# small and safety-critical - predictable matching beats a fuzzier model.
# "turn" is treated as in-place rotation; "slide"/"strafe"/"move sideways"
# is treated as a lateral shift with no rotation - the two are genuinely
# different motions on a mecanum chair, so they get distinct phrases.
VOICE_INTENTS = {
    'forward': ['forward', 'go straight', 'move forward', 'ahead'],
    'backward': ['back', 'backward', 'reverse', 'go back'],
    'strafe_left': ['slide left', 'strafe left', 'move left', 'shift left'],
    'strafe_right': ['slide right', 'strafe right', 'move right', 'shift right'],
    'rotate_left': ['turn left', 'rotate left', 'spin left'],
    'rotate_right': ['turn right', 'rotate right', 'spin right'],
    'stop': ['stop', 'halt', 'freeze', 'brake'],
}


def send_command(command: str):
    with ser_lock:
        arduino.write(command.encode('utf-8'))


def transcribe_audio(audio_file) -> str:
    with sr.AudioFile(audio_file) as source:
        audio = recognizer.record(source)
    # Uses the online Google Web Speech API for recognition accuracy;
    # swap for recognizer.recognize_sphinx(audio) to run fully offline.
    return recognizer.recognize_google(audio).lower()


def parse_intent(transcript: str) -> str | None:
    # Check longer/more specific phrases first so "turn left" isn't
    # accidentally matched by a broader "left" substring, etc.
    for direction, phrases in sorted(
        VOICE_INTENTS.items(), key=lambda item: -max(len(p) for p in item[1])
    ):
        if any(phrase in transcript for phrase in phrases):
            return direction
    return None


@app.route('/voice-command', methods=['POST'])
def voice_command():
    if 'audio' not in request.files:
        return jsonify(error="missing 'audio' file field"), 400

    try:
        transcript = transcribe_audio(request.files['audio'])
    except sr.UnknownValueError:
        return jsonify(error="could not understand audio"), 422
    except sr.RequestError as e:
        return jsonify(error=f"speech recognition service error: {e}"), 503

    direction = parse_intent(transcript)
    if direction is None:
        return jsonify(error="no recognized command in speech", transcript=transcript), 422

    send_command(DIRECTION_TO_COMMAND[direction])
    return jsonify(status='ok', transcript=transcript, direction=direction)


@app.route('/move/<direction>', methods=['POST'])
def move(direction):
    """Manual on-screen button fallback, using the same command path as voice."""
    direction = direction.lower()
    if direction not in DIRECTION_TO_COMMAND:
        return jsonify(error=f"unknown direction '{direction}'"), 400

    send_command(DIRECTION_TO_COMMAND[direction])
    return jsonify(status='ok', direction=direction)


@app.route('/status', methods=['GET'])
def status():
    connected = arduino is not None and arduino.is_open
    return jsonify(status='ok', serial_connected=connected)


@app.errorhandler(Exception)
def handle_unexpected_error(e):
    try:
        send_command('S')
    except Exception:
        pass
    return jsonify(error=str(e)), 500


def main():
    global arduino
    parser = argparse.ArgumentParser(description="AI voice control backend for Smart Wheelchair")
    parser.add_argument('--port', required=True, help='Serial port, e.g. /dev/ttyUSB0 or COM5')
    parser.add_argument('--baud', type=int, default=9600)
    parser.add_argument('--host', default='0.0.0.0')
    parser.add_argument('--http-port', type=int, default=5000)
    args = parser.parse_args()

    arduino = serial.Serial(args.port, args.baud, timeout=1)
    time.sleep(2)  # allow Arduino to reset after serial connect
    print(f"Connected to wheelchair controller on {args.port}")

    app.run(host=args.host, port=args.http_port)


if __name__ == '__main__':
    main()
