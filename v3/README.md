# sq.cart: the 3.0 reader and writer

The reader and writer for the [Squared Cartridge Specification
3.0](../docs/developer/specs/sq-cartridge-3.0.md), as C++23 modules, in
namespace `sq::cart`:

- `sq.cart`: open, look up, read and verify, check signatures, validate.
- `sq.cart.write`: commit, compact, sign. Its own module, so a program that
  only reads carries no compressor.

Nothing here shares code with the 2.0 library in `../src`; 3.0 does not have
to be compatible with it.

```cpp
import std;
import sq.cart;

auto cart = sq::cart::Archive::open("world.sq");
if (!cart.has_value()) { std::println(std::cerr, "world.sq: {}", cart.error().what()); return 1; }
if (auto e = cart->find("world/settlements/9001.json"); e.has_value()) {
    auto bytes = cart->read(*e);                 // verified against its digest
    auto part = cart->read_range(*e, 0, 4096);   // a chunked entry: only those chunks
}
auto report = sq::cart::check("world.sq");       // §12, in full
```

```cpp
import sq.cart.write;

auto w = sq::cart::Writer::open("world.sq");     // takes world.sq.lock (§10.2)
w->put("world/settlements/9001.json", bytes, {.title = "Northford", .flags = sq::cart::flag::r | sq::cart::flag::w});
w->put_range("world/map.bin", offset, patch);    // a chunked entry: only the chunks it touches
w->resize("world/map.bin", 8 << 20);             // cut, or grow with zeros
w->rename("world/map.bin", "maps/world.bin");    // the same runs, named again: nothing copied (§3.6)
w->put_file("video/intro.webm", "/sdcard/intro.webm");  // read at commit, 1 MiB at a time
w->put_range_file("world/map.bin", offset, "patch.bin", 0, n);  // a range, read from a file at commit
w->set_metadata("README.md", {.title = "Read me"});  // no content written again (§3.6)
w->remove("old.txt");
w->sign_with(sq::cart::SigningKey::from_seed(seed, "Jesse"));
auto commit = w->commit();                       // append, flush, spare slot, flush (§10.3)
sq::cart::compact("world.sq");                   // §10.4; or w->compact(), under the writer's own lock

auto id = w->train_dictionary(samples);          // many small, similar entries (§4.3)
w->put("world/settlements/9001.json", record, {.dictionary = *id});
```

Any number of ranges and resizes may be staged for one entry; they apply
in the order given, and `size()` says what the entry's size will be. A
second writer gets a code of `Kind::busy`; `discard()` drops what is staged. A
commit that fails before its record is written cuts the file back to what
it was.

The writer stores what is compressed already (by media type) or would not
shrink 5%, chunks entries past 64 MiB, stores the manifest and mappable
entries, writes a full index first and before the delta chain would pass its
limit, and reads every commit back through the reader before it reports it
done.

## Building

```sh
sqmake test                        # the library, sqcart3 and the tests, then run them (build.lua)
CXX=/usr/lib/llvm-23/bin/clang++ sqmake test
```

Needs clang and libc++ with `import std;`: 23 is what sqterm's packages and
CI use. The std module is built once from the libc++ the compiler names
(`clang++ -stdlib=libc++ -print-library-module-manifest-path`). In sqterm,
`pkg install llvm` brings clang, the sysroot and the runtimes (libc++ with
its module sources).

Offline: everything else is in `../third_party`:

| | |
|---|---|
| `squared-data` | squared's JSON facade, `sq.data` (`../tools/vendor_squared_data.sh` copies it): sq.cart reads and writes JSON only through it |
| `squared-errors` | squared's error shape, `sq.errors`, which sq.data's results carry (the same script copies it) |
| `yyjson-0.12.0` | what sq.data parses with |
| `zstd-1.5.7` | zstd: its decoder alone for readers, the whole library for the writer |
| `monocypher-4.0.3` | Ed25519, from its optional file (§9.3, Appendix B.1) |

## The pieces

| Partition | What |
|---|---|
| `:error` | `Code` and its `Kind`, `Error`, `Result<T>`: squared's shape (sq.errors), below |
| `:bytes` | where the bytes are (pread on a file, or memory), little-endian fields, overflow-checked sums |
| `:sha256` | SHA-256, and the entry digest's tree over 1 MiB leaves (§9.1) |
| `:json` | I-JSON and RFC 8785, through sq.data |
| `:fold` | Unicode for paths (§4.1): full case folding, for paths that collide, and Normalization Form C, which every path must be in (the reader refuses others; `pack` converts a Mac's decomposed names). `casefold.inc` and `nfc.inc` are generated from Python's `str.casefold` and `unicodedata` (`tools/gen_casefold.py`, `tools/gen_nfc.py`); NFC was checked against Python for every code point and 20,000 mixed strings |
| `:zstd` | one frame, its size and window and dictionary checked before it is decoded (§4.3) |
| `:ed25519` | verification that refuses non-canonical encodings (§9.3) |
| `:archive` | `Archive`, `Entry`, `Commit`, signatures, and `check` |

`sqcart3` is both on the command line (installed as `sqcart`, the name it
says in its usage and errors: `pkg install sqcart`): `check`, `ls`, `cat`, `info` and
`unpack` to read; `new`, `put`, `rm`, `mv`, `truncate`, `compact`, `keygen`,
`pack` and `create` to write
(`--sign KEYFILE` signs a commit). `create DIR` packs any folder into
`DIR.sq`: a folder with no `SQ-INF/manifest.json` gets one in the cartridge
(kind `folder`, id `local.DIR`, version `0.1.0`; `--kind`, `--id`,
`--version`, `--title` change them), the folder itself left as it is;
`pack DIR FILE --create` does the same (`docs/developer/plans/create.md`). `sqmake` also builds `sqcart3-read`, the
read commands linked against the reading archives alone: it holds no zstd
compressor.

`pack` and `unpack` hold no file whole: `pack` puts each file with
`put_file` (read at the commit, 1 MiB at a time, chunked past 64 MiB), and
`unpack` writes a chunked entry a verified chunk at a time, into `NAME.part`
renamed to `NAME` once every chunk passed; an entry that is not chunked (64
MiB at most) is read and verified whole first, as before.

| Archive | Holds | Link for |
|---|---|---|
| `libsqcart.a` | sq.cart, sq.data, sq.errors, yyjson, Monocypher | both |
| `libsqcart-unzstd.a` | zstd's decoder | reading only |
| `libsqcart-write.a` | sq.cart.write | writing |
| `libsqcart-zstd.a` | all of zstd (its decoder too: never with `-unzstd`) | writing |

## Opening, and what is checked when

Open reads the header, the superblocks, the commit records down to the full
index, and the manifest, and maps the indexes and string tables in place
(`mmap`, read-only) rather than reading them. Each record `find()` returns
is checked as it is returned; each run must lie in a data region of its own
commit or an earlier one, which the reader learns by walking every commit's
record once, on first need. The whole state (every index's order, every
record, the live count, collisions, features) is checked the first time
something needs all of it: `entries()`, the content digest, `check()`
(§12). On a cartridge of 100,000 entries: open 8 ms, a `find` 9 µs, the
whole state 107 ms.

`find()` returns the entry, or a code of `Kind::not_found` (`not_found`,
or `deleted`), or the error that stops it; `entries()` returns the live
entries, or the error that stops them.

## Errors

Every call that can fail returns `Result<T>`: squared's `sq.errors` shape,
a `std::expected` that does not turn into `bool` (ask `has_value()`). Its
`Error` is 12 bytes and owns nothing:

- `code`: one code a failure (`Code::zstd_broken`, `Code::case_collision`,
  about 170 in all, listed once in `src/error.cppm`); `what()` is its fixed
  text.
- `kind(code)`: the coarse class a caller decides on: `io`, `malformed`,
  `unsupported`, `limit`, `path`, `json`, `integrity`, `not_found`, `busy`,
  `conflict`.
- `at`: the number it concerns: an entry's place in its commit's index, a
  chunk's number, a dictionary's ID, a byte offset or a count; else 0.
- `system`: errno where the system gave one; for a JSON code, sq.data's
  `JsonErrorCode`; else 0.

The Virtual Cartridge Drive (sqdrive) uses the same codes: its own (its
journal, its staging limit, its SQ-INF/ rule) are in the list too, so an
app that uses both checks one kind of error.

The entry's path is not copied in: the caller has it (it asked for it, or
its loop is on it). `check()`'s report is a report, not an error: each
finding keeps its text and its entry's path.

```cpp
if (auto bytes = cart->read(*e); !bytes.has_value()) {
    log(e->path, bytes.error().what());                 // "a broken zstd frame"
    if (kind(bytes.error().code) == sq::cart::Kind::integrity) quarantine(e->path);
}
```

## The tests

`tests/testing.cppm` (`sq.cart.testing`) writes 3.0 cartridges byte by byte
for the tests, including the broken ones a writer must never write, with
real zstd frames and a trained dictionary (`tests/zstd_fixtures.inc`).
`test_redteam.cpp` has one case for each finding of the red-team review
that a reader can see.

## Not yet

- **Staging** is in memory, except `put_file` and `put_range_file`, which read at commit: a
  commit's content is held until it is written. Staging large changes on
  disk, and deciding when to commit, is the Drive's (sqdrive, §10.5).

