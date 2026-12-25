// SPDX-License-Identifier: MIT
//
// sqcart3: format 3.0 on the command line. Built as sqcart3 (beside the
// deprecated 2.0 tool's sources); installed as `sqcart` (sqterm's sqcart
// package, squared-pg's bundle), so that is the name it says in its usage
// and its errors: the command its user typed.
//
//   sqcart3 check FILE                 validate (§12): every entry read and verified
//   sqcart3 ls FILE                    the live entries: flags, size, codec, path, title
//   sqcart3 cat FILE PATH              an entry's content, verified, to stdout
//   sqcart3 info FILE                  the commit, the manifest, the signatures
//   sqcart3 unpack FILE DIR [--merge] [--executable]
//                                      the exploded form (§6): files, and SQ-INF/entries.json;
//                                      --executable: entries flagged x made executable
//
//   sqcart3 new FILE MANIFEST          a new cartridge, its manifest from a file
//   sqcart3 put FILE PATH SOURCE       an entry from a file (- for stdin), committed
//   sqcart3 rm FILE PATH               an entry removed, committed
//   sqcart3 mv FILE FROM TO            an entry renamed, its content not copied (§3.6), committed
//   sqcart3 truncate FILE PATH SIZE    an entry cut or grown with zeros, committed
//   sqcart3 compact FILE               one commit, its live entries only (§10.4)
//   sqcart3 pack DIR FILE [--drop-orphans] [--keep .NAME]... [--leave-out PATH]...
//                                      an exploded cartridge packed, as one commit; a top-level
//                                      dot folder (.git) only when kept by name
//   sqcart3 create DIR [FILE] [pack's options] [--kind K --id ID --version V --title T --case-sensitive]
//                                      any folder packed: a manifest written for it into the
//                                      cartridge (the folder left as it is) unless it has its
//                                      own; FILE is DIR.sq beside the folder unless given
//   sqcart3 pack DIR FILE --create ... pack, with create's manifest when the folder has none
//   sqcart3 keygen KEYFILE             an Ed25519 signing key (a 32-byte seed, in hex, mode 0600)
//
// Options for new, put and rm:
//   --title T --author A --media-type M --flags rwxm --store auto|stored|zstd|chunked
//   --sign KEYFILE [--signer NAME]     sign the commit (§9.3)
//   --fast                             zstd level 3, not 19
//
// Built with -DSQCART3_READ_ONLY it has the first four only, and links no
// compressor (the Makefile's sqcart3-read: proof that a reader carries none).

import std;
import sq.cart;
#ifndef SQCART3_READ_ONLY
import sq.cart.write;
#endif

using namespace sq::cart;

namespace {

int usage() {
    std::println(std::cerr, "usage: sqcart check|ls|info FILE\n"
                            "       sqcartcat FILE PATH\n"
                            "       sqcartunpack FILE DIR [--merge] [--executable]\n"
#ifndef SQCART3_READ_ONLY
                            "       sqcartnew FILE MANIFEST [options]\n"
                            "       sqcartput FILE PATH SOURCE [options]\n"
                            "       sqcartrm FILE PATH [options]\n"
                            "       sqcartmv FILE FROM TO [options]\n"
                            "       sqcarttruncate FILE PATH SIZE [options]\n"
                            "       sqcartcompact FILE\n"
                            "       sqcartpack DIR FILE [--create] [--drop-orphans] [--keep .NAME]... [--leave-out PATH]... [--sign KEYFILE --signer NAME] [--fast]\n"
                            "       sqcart create DIR [FILE] [pack's options]\n"
                            "                     [--kind K --id ID --version V --title T --case-sensitive]\n"
                            "         create, and pack --create: a folder with no SQ-INF/manifest.json gets one\n"
                            "         (kind folder, id local.DIR, version 0.1.0, title DIR); FILE is DIR.sq\n"
                            "       sqcartkeygen KEYFILE\n"
                            "options: --title T --author A --media-type M --flags rwxm\n"
                            "         --store auto|stored|zstd|chunked --sign KEYFILE --signer NAME --fast"
#endif
    );
    return 2;
}

/// An error, said about `about` (the file or entry the command named):
/// its text, the number it is at, and the system's word for errno.
int report(const Error& e, std::string_view about) {
    std::string more;
    if (e.at != 0) more += std::format(" (at {})", e.at);
    if (e.system != 0 && kind(e.code) == Kind::io) more += std::format(": {}", std::strerror(e.system));
    std::println(std::cerr, "sqcart: {}{}{}{}", about, about.empty() ? "" : ": ", e.what(), more);
    return 1;
}

[[maybe_unused]] int fail(std::string_view message) {
    std::println(std::cerr, "sqcart: {}", message);
    return 1;
}

std::string letters(std::uint16_t f) {
    std::string s;
    s += (f & flag::r) ? 'r' : '-';
    s += (f & flag::w) ? 'w' : '-';
    s += (f & flag::x) ? 'x' : '-';
    s += (f & flag::mappable) ? 'm' : '-';
    s += (f & flag::dictionary) ? 'd' : '-';
    return s;
}

std::string_view codec(Codec c) {
    switch (c) {
        case Codec::stored: return "stored";
        case Codec::zstd: return "zstd";
        case Codec::zstd_dict: return "zstd+dict";
        case Codec::chunked: return "chunked";
    }
    return "?";
}

int read_commands(std::string_view cmd, const std::vector<std::string_view>& args) {
    const std::filesystem::path file(args[1]);
    if (cmd == "check" && args.size() == 2) {
        const CheckReport r = check(file);
        for (const Finding& f : r.findings) {
            std::println("{} {}{}{}", f.severity == Finding::Severity::error ? "error  " : "warning", f.entry ? *f.entry : "",
                         f.entry ? ": " : "", f.message);
        }
        if (r.commit) {
            std::println("{}: commit {}, {} entries read and verified, {} valid signature(s): {}", file.string(), r.commit->sequence,
                         r.entries_checked, r.signatures_valid, r.ok() ? "conforming" : "NOT conforming");
        }
        return r.ok() ? 0 : 1;
    }
    auto cart = Archive::open(file);
    if (!cart.has_value()) return report(cart.error(), file.string());
    if (cmd == "unpack" && args.size() >= 3 && args.size() <= 5) {
        UnpackOptions o;
        for (std::size_t i = 3; i < args.size(); ++i) {
            if (args[i] == "--merge") o.merge = true;
            else if (args[i] == "--executable") o.executable = true;
            else return usage();
        }
        auto n = unpack(*cart, std::filesystem::path(args[2]), o);
        if (!n.has_value()) return report(n.error(), file.string());
        std::println("{}: {} entries unpacked into {}", file.string(), *n, args[2]);
        return 0;
    }
    if (cmd == "ls" && args.size() == 2) {
        auto live = cart->entries();
        if (!live.has_value()) return report(live.error(), file.string());
        for (const Entry& e : *live) {
            std::println("{} {:>12} {:<9} {}{}", letters(e.flags), e.size, codec(e.codec), e.path, e.title ? "  \"" + *e.title + "\"" : "");
        }
        return 0;
    }
    if (cmd == "cat" && args.size() == 3) {
        const auto e = cart->find(args[2]);
        if (!e.has_value()) return report(e.error(), args[2]);
        auto bytes = cart->read(*e);
        if (!bytes.has_value()) return report(bytes.error(), file.string());
        std::cout.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
        return 0;
    }
    if (cmd == "info" && args.size() == 2) {
        const Commit& c = cart->commit();
        std::println("id          {}\nversion     {}\nkind        {}", cart->manifest().id, cart->manifest().version, cart->manifest().kind);
        std::println("commit      {} ({} index, delta chain {}), {} live entries", c.sequence,
                     c.index_kind == IndexKind::full ? "full" : "delta", c.chain_length, c.live_count);
        std::println("digest      {}", to_hex(c.content_digest));
        std::println("file        {} bytes, {} trailing", cart->file_size(), cart->trailing_bytes());
        auto sigs = cart->signatures();
        if (!sigs.has_value()) return report(sigs.error(), file.string());
        if (sigs->empty()) std::println("signatures  none (unsigned)");
        for (const SignatureCheck& s : *sigs) {
            std::println("signature   key {} {}{}: {}", to_hex(s.signature.key_id), s.signature.signer.empty() ? "" : "\"" + s.signature.signer + "\" ",
                         s.signature.algorithm == 1 ? "Ed25519" : "unknown",
                         s.state == SignatureState::valid ? "valid" : s.why);
        }
        return 0;
    }
    return usage();
}

#ifndef SQCART3_READ_ONLY

std::optional<std::vector<std::byte>> slurp(std::string_view source) {
    std::vector<char> text;
    if (source == "-") {
        text.assign(std::istreambuf_iterator<char>(std::cin), {});
    } else {
        std::ifstream in{std::filesystem::path(source), std::ios::binary};
        if (!in) return std::nullopt;
        text.assign(std::istreambuf_iterator<char>(in), {});
    }
    const auto b = std::as_bytes(std::span(text));
    return std::vector<std::byte>(b.begin(), b.end());
}

struct Options {
    PutOptions put;
    std::optional<std::string> key_file;
    std::string signer;
    bool fast = false;
};

std::optional<Options> parse_options(std::span<const std::string_view> rest) {
    Options o;
    for (std::size_t i = 0; i < rest.size(); ++i) {
        const std::string_view a = rest[i];
        const bool has_value = i + 1 < rest.size();
        const auto value = [&] { return std::string(rest[++i]); };
        if (a == "--fast") {
            o.fast = true;
        } else if (!has_value) {
            return std::nullopt;
        } else if (a == "--title") {
            o.put.title = value();
        } else if (a == "--author") {
            o.put.author = value();
        } else if (a == "--media-type") {
            o.put.media_type = value();
        } else if (a == "--sign") {
            o.key_file = value();
        } else if (a == "--signer") {
            o.signer = value();
        } else if (a == "--flags") {
            o.put.flags = 0;
            for (const char c : rest[++i]) {
                if (c == 'r') o.put.flags |= flag::r;
                else if (c == 'w') o.put.flags |= flag::w;
                else if (c == 'x') o.put.flags |= flag::x;
                else if (c == 'm') o.put.flags |= flag::mappable;
                else return std::nullopt;
            }
        } else if (a == "--store") {
            const std::string_view s = rest[++i];
            if (s == "auto") o.put.store = Store::automatic;
            else if (s == "stored") o.put.store = Store::stored;
            else if (s == "zstd") o.put.store = Store::zstd;
            else if (s == "chunked") o.put.store = Store::chunked;
            else return std::nullopt;
        } else {
            return std::nullopt;
        }
    }
    return o;
}

std::optional<SigningKey> load_key(const std::string& file, const std::string& signer) {
    std::ifstream in{std::filesystem::path(file)};
    std::string hex;
    in >> hex;
    if (hex.size() != 64) return std::nullopt;
    std::array<std::byte, 32> seed{};
    for (std::size_t i = 0; i < 32; ++i) {
        unsigned v = 0;
        if (std::from_chars(hex.data() + 2 * i, hex.data() + 2 * i + 2, v, 16).ec != std::errc{}) return std::nullopt;
        seed[i] = static_cast<std::byte>(v);
    }
    return SigningKey::from_seed(seed, signer);
}

/// pack, and create: pack with a manifest written for a folder that has
/// none (pack --create the same), its output DIR.sq unless named.
int pack_command(std::string_view cmd, const std::vector<std::string_view>& args) {
    namespace fs = std::filesystem;
    const fs::path folder(args[1]);
    bool create = cmd == "create";
    bool drop = false;
    bool seed_flags = false;
    SeedOptions seed;
    std::vector<std::string> keep, leave_out;
    std::vector<std::string_view> rest;
    std::optional<fs::path> out;
    std::size_t i = 2;
    // pack's FILE is required; create's is optional, the first word that
    // is not a switch.
    if (cmd == "pack") {
        out = fs::path(args[2]);
        i = 3;
    } else if (args.size() > 2 && !args[2].starts_with("--")) {
        out = fs::path(args[2]);
        i = 3;
    }
    for (; i < args.size(); ++i) {
        const std::string_view a = args[i];
        const bool has_value = i + 1 < args.size();
        if (a == "--drop-orphans") {
            drop = true;
        } else if (a == "--create") {
            create = true;
        } else if (a == "--case-sensitive") {
            seed.case_sensitive = seed_flags = true;
        } else if (!has_value && (a == "--keep" || a == "--leave-out" || a == "--kind" || a == "--id" || a == "--version" || a == "--title")) {
            return usage();
        } else if (a == "--keep") {
            keep.emplace_back(args[++i]);
        } else if (a == "--leave-out") {
            leave_out.emplace_back(args[++i]);
        } else if (a == "--kind" || a == "--id" || a == "--version" || a == "--title") {
            std::string& to = a == "--kind" ? seed.kind : a == "--id" ? seed.id : a == "--version" ? seed.version : seed.title;
            to = std::string(args[++i]);
            seed_flags = true;
        } else {
            rest.push_back(a);
        }
    }
    const auto o = parse_options(rest);
    if (!o) return usage();
    if (seed_flags && !create) return fail("--kind, --id, --version, --title and --case-sensitive are for a new manifest: give --create too");
    std::error_code ec;
    if (!fs::is_directory(fs::symlink_status(folder, ec))) return fail(folder.string() + ": not a folder");
    const bool own = fs::exists(fs::symlink_status(folder / "SQ-INF" / "manifest.json", ec));
    if (create && own && seed_flags) {
        return fail(folder.string() + " has its own SQ-INF/manifest.json, packed as it is: --kind, --id, --version, --title and "
                    "--case-sensitive are for a folder without one");
    }
    if (!out) {
        const std::string name = folder_name(folder);
        if (name.empty() || name == "." || name == "..") return fail("name the cartridge: sqcart create DIR FILE");
        out = (fs::absolute(folder, ec).lexically_normal() / "..").lexically_normal() / (name + ".sq");
        // Beside the folder, written as the folder was given.
        fs::path given = folder.lexically_normal();
        if (!given.has_filename()) given = given.parent_path();
        if (given.has_parent_path() && given.filename() == name) out = given.parent_path() / (name + ".sq");
        else if (given.filename() == name) out = fs::path(name + ".sq");
    }
    PackOptions po{.drop_orphans = drop, .keep = std::move(keep), .leave_out = std::move(leave_out)};
    if (create && !own) {
        auto text = seed_manifest(folder, seed);
        if (!text.has_value()) return report(text.error(), folder.string());
        po.seed = std::move(*text);
    }
    std::optional<SigningKey> key;
    if (o->key_file) {
        key = load_key(*o->key_file, o->signer);
        if (!key) return fail("not a key file: " + *o->key_file);
    }
    WriteOptions wo;
    if (o->fast) wo.level = 3;
    // The top-level dot folders pack leaves out (§6), named, so none is
    // left out unseen.
    std::vector<std::string> dots;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (name.starts_with(".") && fs::is_directory(it->symlink_status(ec)) &&
            !std::ranges::contains(po.keep, name) && !std::ranges::any_of(po.leave_out, [&](const std::string& l) { return l == name || l == name + "/"; })) {
            dots.push_back(name);
        }
    }
    std::ranges::sort(dots);
    const bool seeded = po.seed.has_value();
    auto c = pack(folder, *out, wo, std::move(po), std::move(key));
    if (!c.has_value()) {
        if (c.error().code == Code::folder_not_cartridge) {
            return fail(folder.string() + ": no SQ-INF/manifest.json; `sqcart create " + folder.string() +
                        "` (or pack --create) writes one for it");
        }
        if (c.error().code == Code::case_collision && seeded) {
            return fail(folder.string() + ": two paths that are one on a case-insensitive file system: give --case-sensitive "
                        "to pack them for case-sensitive file systems only");
        }
        return report(c.error(), out->string());
    }
    std::println("{}: packed into {}, {} entries{}", folder.string(), out->string(), c->live_count, c->signatures_length ? ", signed" : "");
    if (seeded) {
        auto a = Archive::open(*out);
        if (a.has_value()) {
            const Manifest& m = a->manifest();
            std::println("  a new manifest: kind {}, id {}, version {}", m.kind, m.id, m.version);
        }
    }
    for (const std::string& d : dots) std::println("  left out {}/ (a top-level dot folder: --keep {} packs it)", d, d);
    return 0;
}

int write_commands(std::string_view cmd, const std::vector<std::string_view>& args) {
    const std::filesystem::path file(args[1]);
    if (cmd == "keygen" && args.size() == 2) {
        if (std::filesystem::exists(file)) return fail(file.string() + " is there already");
        std::random_device random;
        std::string hex;
        for (int i = 0; i < 8; ++i) hex += std::format("{:08x}", random());
        {
            std::ofstream out(file);
            out << hex << '\n';
            if (!out) return fail("cannot write " + file.string());
        }
        std::filesystem::permissions(file, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
        const auto key = load_key(file.string(), {});
        const Digest id = sha256(key->public_key);
        std::println("{}: an Ed25519 key, id {} (keep the file secret)", file.string(), to_hex(std::span(id).first(8)));
        return 0;
    }
    if (cmd == "compact" && args.size() == 2) {
        if (auto r = compact(file); !r.has_value()) return report(r.error(), file.string());
        std::println("{}: compacted to {} bytes", file.string(), std::filesystem::file_size(file));
        return 0;
    }
    if ((cmd == "pack" && args.size() >= 3) || cmd == "create") return pack_command(cmd, args);
    const bool four = cmd == "put" || cmd == "mv" || cmd == "truncate";
    const std::size_t positional = four ? 4 : 3;
    if ((cmd != "new" && cmd != "put" && cmd != "rm" && !four) || args.size() < positional) return usage();
    const auto o = parse_options(std::span(args).subspan(positional));
    if (!o) return usage();
    WriteOptions wo;
    if (o->fast) wo.level = 3;
    auto w = cmd == "new" ? Writer::create(file, wo) : Writer::open(file, wo);
    if (!w.has_value()) return report(w.error(), file.string());
    if (o->key_file) {
        auto key = load_key(*o->key_file, o->signer);
        if (!key) return fail("not a key file: " + *o->key_file);
        w->sign_with(std::move(*key));
    }
    if (cmd == "new") {
        auto manifest = slurp(args[2]);
        if (!manifest) return fail("cannot read " + std::string(args[2]));
        if (auto r = w->put("SQ-INF/manifest.json", *manifest, {.media_type = "application/json"}); !r.has_value()) return report(r.error(), "SQ-INF/manifest.json");
    } else if (cmd == "put" && args[3] != "-") {
        // From a file: read at commit, 1 MiB at a time past 64 MiB.
        if (auto r = w->put_file(std::string(args[2]), std::filesystem::path(args[3]), o->put); !r.has_value()) return report(r.error(), args[2]);
    } else if (cmd == "put") {
        auto content = slurp(args[3]);
        if (!content) return fail("cannot read " + std::string(args[3]));
        if (auto r = w->put(std::string(args[2]), *content, o->put); !r.has_value()) return report(r.error(), args[2]);
    } else if (cmd == "mv") {
        if (auto r = w->rename(args[2], std::string(args[3])); !r.has_value()) return report(r.error(), args[2]);
    } else if (cmd == "truncate") {
        std::uint64_t size = 0;
        const auto t = args[3];
        if (std::from_chars(t.data(), t.data() + t.size(), size).ec != std::errc{}) return usage();
        if (auto r = w->resize(args[2], size); !r.has_value()) return report(r.error(), args[2]);
    } else {
        if (auto r = w->remove(args[2]); !r.has_value()) return report(r.error(), args[2]);
    }
    auto c = w->commit();
    if (!c.has_value()) return report(c.error(), file.string());
    std::println("{}: commit {} ({}), {} live entries{}", file.string(), c->sequence, c->index_kind == IndexKind::full ? "full" : "delta",
                 c->live_count, c->signatures_length ? ", signed" : "");
    return 0;
}

#endif

}  // namespace

int main(int argc, char** argv) {
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    if (args.size() < 2) return usage();
    const std::string_view cmd = args[0];
    if (cmd == "check" || cmd == "ls" || cmd == "cat" || cmd == "info" || cmd == "unpack") return read_commands(cmd, args);
#ifndef SQCART3_READ_ONLY
    return write_commands(cmd, args);
#else
    return usage();
#endif
}
