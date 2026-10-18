Fixtures made with the real `minisign` 0.12 and a throw-away **test** key (its secret key was deleted right after;
it signs nothing else):

    minisign -G -W -p test.pub -s test.key
    minisign -S -s test.key -m SHA256SUMS -t "timestamp:0 file:SHA256SUMS hashed"
    minisign -S -l -s test.key -m SHA256SUMS.legacy -t "legacy test"   # "Ed" (not prehashed)

They prove zreader's verifier reads minisign's own output. This is **not** the release key.
The SHA256SUMS content is the real v0.1.8 one (a sample; nothing depends on it being current).
