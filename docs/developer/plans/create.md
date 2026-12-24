# sqcart create: a cartridge from a plain folder

Status: planned and built, December 24, 2026.

## What Jesse asked for

> the whole point of a utility like this is so i do not have to write on
> by hand. Add a create command and a convenience switch. that takes a
> folder adds the manifest, packs and conpresses it.

`sqcart pack gitstuff gitstuff.sq` refused a plain folder ("the folder is
not a cartridge: no SQ-INF/manifest.json"), because `pack` only packs an
exploded cartridge (spec §6). The convenience switch is a flag on `pack`
that writes the manifest when the folder has none (his "thats fine" to that
reading, December 24).

## How other tools do it

| Tool | From a plain folder | Manifest | Output name |
|---|---|---|---|
| `tar -czf out.tgz dir` | yes | none | given |
| `zip -r out.zip dir` | yes | none | given |
| `jar --create --file out.jar -C dir .` | yes | `META-INF/MANIFEST.MF` written for you; `--manifest FILE` to give one, `-M` for none | given |
| `npm init -y`, then `npm pack` | yes | `package.json` written with defaults from the folder name (name, version 1.0.0) | `<name>-<version>.tgz` |
| `cargo init` | yes | `Cargo.toml` from the folder name, version 0.1.0 | n/a |
| sqcart 2.0 `create` (app/src/cmd_create.cpp) | yes | seeded, but `--kind` was required | `-o`, else beside the folder |

What users of these say they like is jar's and npm's: one command that
works on a folder that knows nothing about the format, with defaults taken
from the folder's name, and a flag for each default they want to change.
What they dislike: a required flag with no default (2.0's `--kind`, `tar`
without `-f`), and a tool that quietly writes into the folder it was given
(npm's `init` does, which is why it is its own command).

## The end goal

1. `sqcart create DIR [FILE]` packs any folder, with no flags:
   - FILE defaults to `DIR.sq` beside the folder (`gitstuff` gives
     `gitstuff.sq`; `.` gives the current folder's name).
   - The folder is left as it is. The manifest is written into the
     cartridge only, as jar does. `sqcart unpack` of the result gives a
     folder that `sqcart pack` takes as it is.
   - Every file is compressed with zstd (level 19, `--fast` for 3), chunked
     past 64 MiB, as `pack` already does.
2. The seeded manifest, all of it from the folder:
   `format` squared-cartridge, `format_version` 3, `kind` `folder`,
   `id` `local.<folder name>` (lower case, `[a-z0-9_]`, as 2.0 §5.2),
   `version` `0.1.0`, `tree` `.`, `title` the folder's name.
   `--kind`, `--id`, `--version`, `--title` and `--case-sensitive` change
   them.
3. A folder that has its own manifest is packed with it: `create` never
   overwrites one. Giving one of the manifest flags then is an error,
   so a flag is never silently ignored.
4. `sqcart pack DIR FILE --create` does the same as `create`, for when the
   output is named anyway.
5. Everything `pack` takes works with both: `--keep .git`, `--leave-out`,
   `--drop-orphans`, `--sign KEYFILE --signer NAME`, `--fast`.
6. Top-level dot folders (`.git`, a tool's working state) stay out, as spec
   §6 says, and `create` names each one it left out, with the `--keep`
   that would pack it.
7. The seed is in the library (`seed_manifest`, `PackOptions::seed`), so
   sqIDE, square and sqdrive can make a cartridge from a folder the same way.

## Extension options, later

- `--write-manifest`: also save the seeded manifest into the folder, so it
  becomes an exploded cartridge to edit.
- `--replace`: overwrite an existing FILE (today it refuses, as `pack` does).
- A kind's own seed (a consumer's section for `template`, `plugin`), given
  by the consumer, not by sqcart.

## Decisions taken here

- Default kind `folder`: spec §5.2.1 leaves kinds to consumers, and no
  existing kind (`asset_bundle`, `package`, ...) means "a folder of files";
  a consumer that wants another passes `--kind`.
- Default id prefix `local.`: two segments, as 2.0 §5.2 requires, and
  plainly not a published id.
- The tool's own code style is kept (the file is K&R throughout), so one
  file has one style.
