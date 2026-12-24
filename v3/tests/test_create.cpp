// SPDX-License-Identifier: MIT
//
// A plain folder packed (sqcart create, pack --create): the manifest
// seed_manifest() writes, the shapes it refuses, the folder left as it
// is, a folder's own manifest winning, and the round trip through the
// exploded form.

import std;
import sq.cart;
import sq.cart.write;
import sq.cart.testing;

using namespace sq::cart;
using namespace sq::cart::testing;
namespace fs = std::filesystem;

namespace {

fs::path root() {
    static const fs::path d = fs::temp_directory_path() /
                              std::format("sqcart-create-{}", std::chrono::steady_clock::now().time_since_epoch().count());
    return d;
}

void write(const fs::path& p, std::string_view text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

WriteOptions quick() {
    WriteOptions o;
    o.sync = false;
    o.level = 3;
    o.commit_time = 0;
    return o;
}

}  // namespace

int main() {
    fs::remove_all(root());
    const fs::path plain = root() / "Git Stuff";
    write(plain / "notes.txt", "what to keep\n");
    write(plain / "sub/b.md", "# b\n");
    write(plain / ".gitconfig", "[user]\n");
    write(plain / ".git/HEAD", "ref: refs/heads/main\n");

    // The defaults, all from the folder.
    check(folder_name(plain) == "Git Stuff" && folder_name(plain.string() + "/") == "Git Stuff", "a folder's name, with a trailing /");
    auto text = seed_manifest(plain);
    check(text.has_value(), "a seed");
    auto m = parse_manifest(*text);
    check(m.has_value(), "the seed reads as a manifest");
    check(m->kind == "folder" && m->id == "local.git_stuff" && m->version == "0.1.0" && !m->case_sensitive,
          "kind folder, id local.<name>, version 0.1.0");
    check(text->contains("\"title\": \"Git Stuff\"") && text->contains("\"tree\": \".\""), "title the folder's name, tree .");
    check(folder_name(root() / "2024 photos") == "2024 photos" && parse_manifest(*seed_manifest(root() / "2024 photos"))->id == "local.x2024_photos",
          "an id segment starts with a letter");

    // Given members, and the shapes refused.
    auto given = seed_manifest(plain, {.kind = "backup", .id = "me.git_stuff", .version = "1.2.0-alpha.1+b5", .title = "Mine", .case_sensitive = true});
    check(given.has_value() && parse_manifest(*given)->id == "me.git_stuff" && parse_manifest(*given)->case_sensitive, "given members");
    check(seed_manifest(plain, {.kind = "Backup"}).error().code == Code::seed_kind, "a kind in capitals is refused");
    check(seed_manifest(plain, {.kind = "a.b"}).error().code == Code::seed_kind, "a kind with a dot is refused");
    check(seed_manifest(plain, {.id = "single"}).error().code == Code::seed_id, "an id of one segment is refused");
    check(seed_manifest(plain, {.id = "a.b.c.d.e.f.g.h.i"}).error().code == Code::seed_id, "an id of nine segments is refused");
    check(seed_manifest(plain, {.id = "a..b"}).error().code == Code::seed_id, "an empty segment is refused");
    check(seed_manifest(plain, {.version = "1.0"}).error().code == Code::seed_version, "a version of two numbers is refused");
    check(seed_manifest(plain, {.version = "01.0.0"}).error().code == Code::seed_version, "a leading zero is refused");
    check(seed_manifest(plain, {.version = "1.0.0-"}).error().code == Code::seed_version, "an empty pre-release is refused");

    // Packed without the seed: refused, as before.
    check(pack(plain, root() / "refused.sq", quick()).error().code == Code::folder_not_cartridge, "a plain folder needs the seed");
    check(!fs::exists(root() / "refused.sq"), "a refused pack leaves no cartridge");

    // Packed with it: the folder unchanged, the manifest in the cartridge.
    const fs::path cart = root() / "git_stuff.sq";
    auto c = pack(plain, cart, quick(), {.seed = *text});
    check(c.has_value(), c.has_value() ? "a plain folder packed" : c.error().what());
    check(!fs::exists(plain / "SQ-INF"), "the folder is left as it is");
    auto a = Archive::open(cart);
    check(a.has_value() && a->manifest().id == "local.git_stuff", "the cartridge has the seeded manifest");
    check(a->entries()->size() == 4, "manifest, notes, sub/b.md, .gitconfig");
    check(!a->find(".git/HEAD").has_value() && a->find(".gitconfig").has_value(), "a top-level dot folder left out, a dot file kept");
    auto bytes = a->read(*a->find("SQ-INF/manifest.json"));
    check(bytes.has_value() && std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()) == *text, "the seed's bytes");
    check(check(cart).ok(), "check passes");

    // With .git kept, and signed: a seeded manifest is there to sign with.
    auto kept = pack(plain, root() / "kept.sq", quick(), {.keep = {".git"}, .seed = *text});
    check(kept.has_value() && Archive::open(root() / "kept.sq")->find(".git/HEAD").has_value(), "--keep .git with a seed");

    // A folder's own manifest wins over the seed.
    const fs::path own = root() / "own";
    write(own / "SQ-INF/manifest.json", R"({"format":"squared-cartridge","format_version":3,"kind":"kit","id":"org.own","version":"2.0.0"})");
    write(own / "a", "a");
    auto oc = pack(own, root() / "own.sq", quick(), {.seed = *text});
    check(oc.has_value() && Archive::open(root() / "own.sq")->manifest().id == "org.own", "the folder's own manifest wins");

    // Not a folder; a manifest that is a folder.
    check(pack(root() / "missing", root() / "missing.sq", quick(), {.seed = *text}).error().code == Code::not_a_folder, "no folder");
    const fs::path odd = root() / "odd";
    fs::create_directories(odd / "SQ-INF/manifest.json");
    check(pack(odd, root() / "odd.sq", quick(), {.seed = *text}).error().code == Code::not_a_file, "a manifest that is a folder is refused");

    // Unpacked and packed again: the same content digest.
    const fs::path exploded = root() / "exploded";
    check(unpack(*a, exploded).has_value() && fs::exists(exploded / "SQ-INF/manifest.json"), "unpacked, with its manifest");
    auto again = pack(exploded, root() / "again.sq", quick());
    check(again.has_value() && again->content_digest == a->commit().content_digest, "packed again: the same content digest");

    fs::remove_all(root());
    return report("create");
}
