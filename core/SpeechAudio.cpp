#include "SpeechAudio.hpp"

#include <QtEndian>

namespace zreader {

PcmAudio parseWav(const QByteArray& wav) {
  if (wav.size() < 12 || !wav.startsWith("RIFF") || wav.mid(8, 4) != "WAVE") {
    return {};
  }
  PcmAudio audio;
  qsizetype at = 12;
  while (at + 8 <= wav.size()) {
    const QByteArray id = wav.mid(at, 4);
    const qsizetype size = qFromLittleEndian<quint32>(wav.constData() + at + 4);
    const qsizetype body = at + 8;
    if (size > wav.size() - body) {
      return {};
    }
    if (id == "fmt " && size >= 16) {
      const char* fmt = wav.constData() + body;
      const bool pcm16 = qFromLittleEndian<quint16>(fmt) == 1 && qFromLittleEndian<quint16>(fmt + 14) == 16;
      if (!pcm16) {
        return {};
      }
      audio.channels = qFromLittleEndian<quint16>(fmt + 2);
      audio.sampleRate = static_cast<int>(qFromLittleEndian<quint32>(fmt + 4));
    } else if (id == "data") {
      if (!audio.isValid()) {
        return {};
      }
      audio.samples = wav.mid(body, size);
      return audio;
    }
    at = body + size + (size & 1);  // chunks are padded to an even length
  }
  return {};
}

}  // namespace zreader
