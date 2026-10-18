# TweetNaCl

`tweetnacl.c` and `tweetnacl.h` are the unmodified TweetNaCl 20140427 sources (Daniel J. Bernstein, Wesley Janssen,
Tanja Lange, Peter Schwabe and others), **in the public domain**, from <https://tweetnacl.cr.yp.to/20140427/>.

| file | SHA-256 |
|---|---|
| `tweetnacl.c` | `02e65bc3013ff2168983365e55906bc783c4c7e0a60d8100f17bb303a17175c4` |
| `tweetnacl.h` | `43f29ad721d9927b747b0100ab4160c119e7bb180c7c98a66e4bf79d31244287` |

zreader uses it for one thing: checking the Ed25519 (minisign) signature on a release's `SHA256SUMS`
(`core/Minisign.cpp`), so the in-app updater needs no extra system library (`libsodium`) in the `.deb` or the `.dmg`.
Only `crypto_sign_open` (with its SHA-512, `crypto_hash`) is used by the app. The tests also call `crypto_sign_keypair` and
`crypto_sign` to sign fixtures with a throw-away key made at run time.

TweetNaCl asks the embedding program for `randombytes()`; `core/Randombytes.cpp` supplies it from Qt's system random
generator (the app never calls it).
