# Local speech and test audio

The Win64 installer downloads the following model archives from the sherpa-onnx
[ASR releases](https://github.com/k2-fsa/sherpa-onnx/releases/tag/asr-models)
and [TTS releases](https://github.com/k2-fsa/sherpa-onnx/releases/tag/tts-models).
Model files, phonemizer data and Python wheels live under the Windows user's
local application data directory. The installer pins their SHA-256 hashes.
The Git tree and game archives contain no model weights.

- [KittenML KittenTTS Nano 0.8 int8](https://huggingface.co/KittenML/kitten-tts-nano-0.8-int8) supplies eight English synthetic speakers at 24 kHz. The download contains its license and eSpeak NG data.
- [NVIDIA Parakeet TDT-CTC 110M](https://huggingface.co/nvidia/parakeet-tdt_ctc-110m) uses the quantized English CTC model for 16 kHz speech recognition.
- [sherpa-onnx](https://github.com/k2-fsa/sherpa-onnx) 1.13.3 CPU and NumPy 2.3.5 run in a per-user Python 3.12 environment. The optional localhost conversation model is the existing Ollama llama3.2:3b installation.

## Question fixtures

RecallQuestion.wav and SmallTalk.wav contain original English test prompts
spoken by two synthetic catalog voices through OpenAI Sound. The first take
of each question was trimmed to four seconds, mixed to mono and resampled
to 16 kHz PCM16. They contain no player recordings. They are Git LFS inputs
to the opt-in desktop test, excluded from the playable package. The original
takes and their matching continuation data remain private to the creator.
