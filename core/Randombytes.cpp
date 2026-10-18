// TweetNaCl (third_party/tweetnacl) needs the embedding program to provide randombytes(). Only key generation and
// signing call it; the app's update check verifies signatures only, so in the app it is never reached. The tests use
// it to make a throw-away signing key.
#include <QRandomGenerator>

extern "C" void randombytes(unsigned char* buffer, unsigned long long length) {
  QRandomGenerator* rng = QRandomGenerator::system();
  for (unsigned long long i = 0; i < length;) {
    const quint32 word = rng->generate();
    for (int b = 0; b < 4 && i < length; ++b, ++i) {
      buffer[i] = static_cast<unsigned char>(word >> (8 * b));
    }
  }
}
