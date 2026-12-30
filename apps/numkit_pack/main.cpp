// SPDX-License-Identifier: 0BSD
// apps/numkit_pack/main.cpp — Pure-Keel build-time `.nkpkg` & `registry.json` bundler.
// Runs natively on Desktop and via Node (`-sENVIRONMENT=node -sNODERAWFS=1`) under Emscripten.

#include "domain_showcases.hpp"
#include "doxygen_extractor.hpp"

#include <keel/algo.h>
#include <keel/array.h>
#include <keel/compress/zip.h>
#include <keel/core.h>
#include <keel/crypto/digest.h>
#include <keel/format.h>
#include <keel/fs.h>
#include <keel/io.h>
#include <keel/json.h>
#include <keel/string.h>
#include <keel/utf8.h>

namespace {

constexpr char kHex[16] = {
    '0','1','2','3','4','5','6','7','8','9','a','b','c','d','e','f'
};

struct VirtualFile {
    keel::String archivePath;
    keel::Array<keel::u8> data;
};

struct ExampleMeta {
    keel::String path;
    keel::String title;
    keel::String domain;
};

struct BuiltArtifact {
    keel::String name;
    keel::String version;
    keel::String description;
    keel::String author;
    keel::String license;
    keel::String domain;
    keel::String kind;
    keel::String platform;
    keel::String filename;
    keel::String sha256;
    keel::u64 bytes = 0ULL;
    keel::Array<ExampleMeta> examples;
    keel::Array<keel::String> helpTopics;
};

keel::Array<keel::u8> textToBytes(keel::StringRef text)
{
    keel::Array<keel::u8> out;
    out.resize(text.size(), 0u);
    for (keel::usize i = 0u; i < text.size(); ++i) {
        out[i] = keel::as<keel::u8>(text[i]);
    }
    return out;
}

keel::String sha256Hex(keel::ByteRef bytes)
{
    const auto dig = keel::crypto::Sha256::hash(bytes);
    keel::String hex;
    hex.reserve(64u);
    for (keel::usize i = 0u; i < dig.size(); ++i) {
        hex.push_back(kHex[(dig[i] >> 4u) & 0x0Fu]);
        hex.push_back(kHex[dig[i] & 0x0Fu]);
    }
    return hex;
}

keel::String extractTitleFromScript(keel::StringRef src, keel::StringRef fallback)
{
    keel::usize pos = 0u;
    while (pos < src.size()) {
        const keel::usize nl = src.find('\n', pos);
        const keel::usize end = (nl == keel::kInvalidIndex) ? src.size() : nl;
        keel::StringRef line = src.substr(pos, end - pos).trim();
        pos = (nl == keel::kInvalidIndex) ? src.size() : (nl + 1u);
        if (!line.empty()) {
            if (line[0u] == '%') {
                while (!line.empty() && (line[0u] == '%' || line[0u] == ' ' || line[0u] == '\t' || line[0u] == '=')) {
                    line = line.substr(1u);
                }
                if (!line.trim().empty()) return keel::String::from(line.trim());
            } else {
                break;
            }
        }
    }
    return keel::String::from(fallback);
}

bool containsStr(keel::ArrayRef<keel::String> list, keel::StringRef s) noexcept
{
    for (keel::usize i = 0u; i < list.size(); ++i) {
        if (list[i].as_ref() == s) return true;
    }
    return false;
}

keel::String buildManifestJson(
    keel::StringRef name,
    keel::StringRef version,
    keel::StringRef description,
    keel::StringRef author,
    keel::StringRef license,
    keel::StringRef platform,
    keel::StringRef kind,
    keel::StringRef library,
    bool hasSrcPath,
    keel::ArrayRef<keel::String> exportsList,
    keel::ArrayRef<ExampleMeta> examples,
    keel::ArrayRef<keel::String> helpTopics
)
{
    keel::String out;
    keel::json::WriteOptions opts{};
    opts.pretty = true;
    opts.indent_spaces = 2u;
    keel::json::Writer w(out, opts);
    w.begin_object();
    w.field("formatVersion", keel::u32{1u});
    w.field("name", name);
    w.field("version", version);
    w.field("description", description);
    w.field("author", author);
    w.field("license", license);
    w.field("platform", platform);
    w.field("kind", kind);
    w.field("library", library);
    if (hasSrcPath) {
        w.key("paths");
        w.begin_array();
        w.string_value("src");
        w.end_array();
    }
    if (!exportsList.empty()) {
        w.key("exports");
        w.begin_array();
        for (keel::usize i = 0u; i < exportsList.size(); ++i) {
            w.string_value(exportsList[i].as_ref());
        }
        w.end_array();
    }
    if (!examples.empty()) {
        w.key("examples");
        w.begin_array();
        for (keel::usize i = 0u; i < examples.size(); ++i) {
            w.begin_object();
            w.field("path", examples[i].path.as_ref());
            w.field("title", examples[i].title.as_ref());
            w.field("domain", examples[i].domain.as_ref());
            w.end_object();
        }
        w.end_array();
    }
    if (!helpTopics.empty()) {
        w.key("helpTopics");
        w.begin_array();
        for (keel::usize i = 0u; i < helpTopics.size(); ++i) {
            w.string_value(helpTopics[i].as_ref());
        }
        w.end_array();
    }
    w.end_object();
    w.finish();
    out.push_back('\n');
    return out;
}

bool writeNkpkgArchive(
    keel::StringRef outDir,
    keel::Array<VirtualFile> &files,
    BuiltArtifact &meta
)
{
    keel::sort(files.begin(), files.end(), [](const VirtualFile &a, const VirtualFile &b) {
        if (a.archivePath == "manifest.json" && b.archivePath != "manifest.json") return true;
        if (b.archivePath == "manifest.json" && a.archivePath != "manifest.json") return false;
        return a.archivePath < b.archivePath;
    });

    keel::compress::ZipWriter zw;
    for (keel::usize i = 0u; i < files.size(); ++i) {
        if (!keel::compress::is_safe_zip_path(files[i].archivePath.as_ref())) {
            keel::eprint("numkit_pack: unsafe archive path '{}'\n", files[i].archivePath);
            return false;
        }
        if (zw.add_file(files[i].archivePath.as_ref(), files[i].data.as_ref(), 6).is_err()) {
            return false;
        }
    }
    const keel::Array<keel::u8> zipBytes = zw.finish("numkit-nkpkg-v1");
    meta.bytes = keel::as<keel::u64>(zipBytes.size());
    meta.sha256 = sha256Hex(zipBytes.as_ref());
    meta.filename = keel::format("{}-{}-{}.nkpkg", meta.name, meta.version, meta.platform);

    const keel::String fullOut = keel::path_join(outDir, meta.filename.as_ref());
    if (keel::fs_write_file(fullOut.as_ref(), zipBytes.as_ref()).is_err()) {
        return false;
    }
    const keel::String sidecar = keel::format("{}.sha256", fullOut);
    const keel::String scText = keel::format("{}  {}\n", meta.sha256, meta.filename);
    return keel::fs_write_text(sidecar.as_ref(), scText.as_ref()).is_ok();
}

bool packDemoFolderPackage(keel::StringRef pkgDir, keel::StringRef outDir, BuiltArtifact &outArt)
{
    const keel::String mfPath = keel::path_join(pkgDir, "manifest.json");
    auto mfText = keel::fs_read_text(mfPath.as_ref());
    if (mfText.is_err()) return false;
    auto doc = keel::json::parse(mfText.value().as_ref());
    if (doc.is_err() || !doc.value().root().is_object()) return false;
    const keel::json::ObjectView obj = doc.value().root().object_or_empty();

    outArt.name = keel::String::from(obj["name"].str_or());
    outArt.version = keel::String::from(obj["version"].str_or("1.0.0"));
    outArt.description = keel::String::from(obj["description"].str_or());
    outArt.author = keel::String::from(obj["author"].str_or("NumKit"));
    outArt.license = keel::String::from(obj["license"].str_or("0BSD"));
    outArt.platform = keel::String::from(obj["platform"].str_or("any"));
    outArt.kind = keel::String::from(obj["kind"].str_or("package"));
    outArt.domain = outArt.name.clone();

    keel::Array<keel::String> exportsList;
    if (obj["exports"].is_array()) {
        const auto arr = obj["exports"].array_or_empty();
        for (keel::usize i = 0u; i < arr.size(); ++i) {
            const keel::StringRef s = arr[i].str_or();
            if (!s.empty()) exportsList.push_back(keel::String::from(s));
        }
    }

    keel::Array<VirtualFile> vfiles;
    bool hasSrc = false;
    const keel::String normBase = keel::path_normalize(pkgDir);
    keel::discard(keel::fs_walk_dir(normBase.as_ref(), [&](const keel::DirEntry &ent) {
        if (!ent.is_file || ent.name == "manifest.json" || ent.name[0u] == '.') return true;
        const keel::String normFull = keel::path_normalize(ent.full_path);
        if (normFull.size() <= normBase.size() + 1u) return true;
        keel::String rel = keel::String::from(normFull.as_ref().substr(normBase.size() + 1u));
        for (keel::usize i = 0u; i < rel.size(); ++i) {
            if (rel[i] == '\\') rel[i] = '/';
        }
        auto bytes = keel::fs_read_file(normFull.as_ref());
        if (bytes.is_err()) return true;

        if (rel.starts_with("src/")) {
            hasSrc = true;
            const keel::StringRef stem = keel::path_stem(rel.as_ref());
            if (!stem.empty() && !containsStr(outArt.helpTopics.as_ref(), stem)) {
                outArt.helpTopics.push_back(keel::String::from(stem));
            }
        } else if (rel.starts_with("docs/")) {
            const keel::StringRef stem = keel::path_stem(rel.as_ref());
            if (!stem.empty() && !containsStr(outArt.helpTopics.as_ref(), stem)) {
                outArt.helpTopics.push_back(keel::String::from(stem));
            }
        } else if (rel.starts_with("examples/")) {
            const keel::StringRef relEx = rel.as_ref().substr(9u);
            keel::String title = keel::String::from(relEx);
            if (auto txt = keel::fs_read_text(normFull.as_ref()); txt.is_ok()) {
                title = extractTitleFromScript(txt.value().as_ref(), relEx);
            }
            outArt.examples.push_back(ExampleMeta{
                keel::String::from(relEx),
                keel::move(title),
                outArt.domain.clone()
            });
        }

        vfiles.push_back(VirtualFile{keel::move(rel), keel::move(bytes.value())});
        return true;
    }));

    const keel::String mfOut = buildManifestJson(
        outArt.name.as_ref(), outArt.version.as_ref(), outArt.description.as_ref(),
        outArt.author.as_ref(), outArt.license.as_ref(), outArt.platform.as_ref(),
        outArt.kind.as_ref(), "", hasSrc, exportsList.as_ref(),
        outArt.examples.as_ref(), outArt.helpTopics.as_ref()
    );
    vfiles.push_back(VirtualFile{keel::String::from("manifest.json"), textToBytes(mfOut.as_ref())});
    return writeNkpkgArchive(outDir, vfiles, outArt);
}

bool packExampleResourceBundle(
    keel::StringRef repoRoot,
    keel::StringRef outDir,
    keel::StringRef bundleName,
    keel::StringRef description,
    keel::ArrayRef<keel::StringRef> exampleFiles,
    BuiltArtifact &outArt
)
{
    outArt.name = keel::String::from(bundleName);
    outArt.version = keel::String::from("1.0.0");
    outArt.description = keel::String::from(description);
    outArt.author = keel::String::from("NumKit");
    outArt.license = keel::String::from("0BSD");
    outArt.domain = keel::String::from(bundleName);
    outArt.kind = keel::String::from("resource");
    outArt.platform = keel::String::from("any");

    keel::Array<VirtualFile> vfiles;
    for (keel::usize i = 0u; i < exampleFiles.size(); ++i) {
        const keel::String p = keel::path_join(repoRoot, "examples", exampleFiles[i]);
        auto bytes = keel::fs_read_file(p.as_ref());
        if (bytes.is_err()) continue;
        keel::String title = keel::String::from(exampleFiles[i]);
        if (auto txt = keel::fs_read_text(p.as_ref()); txt.is_ok()) {
            title = extractTitleFromScript(txt.value().as_ref(), exampleFiles[i]);
        }
        outArt.examples.push_back(ExampleMeta{
            keel::String::from(exampleFiles[i]),
            keel::move(title),
            keel::String::from(bundleName)
        });
        vfiles.push_back(VirtualFile{
            keel::format("examples/{}", exampleFiles[i]),
            keel::move(bytes.value())
        });
    }

    const keel::Array<keel::String> emptyStrs;
    const keel::String mfOut = buildManifestJson(
        bundleName, "1.0.0", outArt.description.as_ref(), "NumKit", "0BSD",
        "any", "resource", "", false, emptyStrs.as_ref(),
        outArt.examples.as_ref(), outArt.helpTopics.as_ref()
    );
    vfiles.push_back(VirtualFile{keel::String::from("manifest.json"), textToBytes(mfOut.as_ref())});
    return writeNkpkgArchive(outDir, vfiles, outArt);
}

bool packOfficialToolbox(
    keel::StringRef repoRoot,
    keel::StringRef tbName,
    keel::StringRef targetPlatform,
    keel::StringRef binModulesDir,
    keel::StringRef outDir,
    BuiltArtifact &outArt
)
{
    const keel::String tbDir = keel::path_join(repoRoot, "modules", tbName);
    const keel::String mfPath = keel::path_join(tbDir, "manifest.json");
    auto mfText = keel::fs_read_text(mfPath.as_ref());
    if (mfText.is_err()) return false;
    auto doc = keel::json::parse(mfText.value().as_ref());
    if (doc.is_err() || !doc.value().root().is_object()) return false;
    const keel::json::ObjectView obj = doc.value().root().object_or_empty();

    outArt.name = keel::String::from(tbName);
    outArt.version = keel::String::from(obj["version"].str_or("0.1.0"));
    outArt.description = keel::String::from(obj["description"].str_or());
    outArt.author = keel::String::from(obj["author"].str_or("NumKit"));
    outArt.license = keel::String::from(obj["license"].str_or("0BSD"));
    outArt.domain = keel::String::from(tbName);
    outArt.kind = keel::String::from("package");
    outArt.platform = keel::String::from(targetPlatform);

    keel::Array<keel::String> exportsList;
    if (obj["exports"].is_array()) {
        const auto arr = obj["exports"].array_or_empty();
        for (keel::usize i = 0u; i < arr.size(); ++i) {
            const keel::StringRef fn = arr[i].str_or();
            if (!fn.empty() && !fn.contains('.')) {
                exportsList.push_back(keel::String::from(fn));
            }
        }
    }

    keel::Array<VirtualFile> vfiles;
    static constexpr keel::StringRef kMetaFiles[] = {"LICENSE", "README.md"};
    for (keel::usize i = 0u; i < 2u; ++i) {
        const keel::String p = keel::path_join(tbDir, kMetaFiles[i]);
        if (auto b = keel::fs_read_file(p.as_ref()); b.is_ok()) {
            vfiles.push_back(VirtualFile{keel::String::from(kMetaFiles[i]), keel::move(b.value())});
        }
    }

    // Extract rich lazy-loadable Doxygen reference docs for all exported toolbox functions.
    const numkit_pack_detail::ToolboxDocExtractor docExtractor(repoRoot, tbName);
    for (keel::usize i = 0u; i < exportsList.size(); ++i) {
        const keel::StringRef fn = exportsList[i].as_ref();
        outArt.helpTopics.push_back(keel::String::from(fn));
        const keel::String docBody = docExtractor.buildMarkdownDoc(
            fn, tbName, outArt.description.as_ref()
        );
        vfiles.push_back(VirtualFile{
            keel::format("docs/{}.md", fn),
            textToBytes(docBody.as_ref())
        });
    }

    // Attach domain showcase example(s).
    if (tbName == "signal") {
        const keel::String exPath = keel::path_join(repoRoot, "examples", "audio_waveform_spectrogram.m");
        if (auto b = keel::fs_read_file(exPath.as_ref()); b.is_ok()) {
            keel::String title = keel::String::from("audio_waveform_spectrogram.m");
            if (auto t = keel::fs_read_text(exPath.as_ref()); t.is_ok()) {
                title = extractTitleFromScript(t.value().as_ref(), "audio_waveform_spectrogram.m");
            }
            outArt.examples.push_back(ExampleMeta{
                keel::String::from("audio_waveform_spectrogram.m"),
                keel::move(title),
                keel::String::from("signal")
            });
            vfiles.push_back(VirtualFile{
                keel::String::from("examples/audio_waveform_spectrogram.m"),
                keel::move(b.value())
            });
        }
    } else if (tbName == "audio") {
        const keel::String exPath = keel::path_join(repoRoot, "examples", "realtime_audio_waterfall.m");
        if (auto b = keel::fs_read_file(exPath.as_ref()); b.is_ok()) {
            keel::String title = keel::String::from("realtime_audio_waterfall.m");
            if (auto t = keel::fs_read_text(exPath.as_ref()); t.is_ok()) {
                title = extractTitleFromScript(t.value().as_ref(), "realtime_audio_waterfall.m");
            }
            outArt.examples.push_back(ExampleMeta{
                keel::String::from("realtime_audio_waterfall.m"),
                keel::move(title),
                keel::String::from("audio")
            });
            vfiles.push_back(VirtualFile{
                keel::String::from("examples/realtime_audio_waterfall.m"),
                keel::move(b.value())
            });
        }
    } else {
        keel::String exFile;
        const keel::String exCode = numkit_pack_detail::domainShowcaseScript(tbName, exFile);
        if (!exFile.empty() && !exCode.empty()) {
            outArt.examples.push_back(ExampleMeta{
                exFile.clone(),
                extractTitleFromScript(exCode.as_ref(), exFile.as_ref()),
                keel::String::from(tbName)
            });
            vfiles.push_back(VirtualFile{
                keel::format("examples/{}", exFile),
                textToBytes(exCode.as_ref())
            });
        }
    }

    // On native Desktop platforms, embed built shared library inside `lib/` if available.
    keel::String libField;
    if (targetPlatform != "wasm32" && targetPlatform != "any" && !binModulesDir.empty()) {
        const keel::String modBinDir = keel::path_join(binModulesDir, tbName);
        if (keel::fs_is_dir(modBinDir.as_ref())) {
            keel::discard(keel::fs_read_dir(modBinDir.as_ref(), [&](const keel::DirEntry &ent) {
                if (!ent.is_file) return true;
                const keel::StringRef ext = keel::path_extension(ent.name);
                if (keel::ascii_equals_ignore_case(ext, ".dll") ||
                    keel::ascii_equals_ignore_case(ext, ".so") ||
                    keel::ascii_equals_ignore_case(ext, ".dylib")) {
                    if (auto libBytes = keel::fs_read_file(ent.full_path); libBytes.is_ok()) {
                        vfiles.push_back(VirtualFile{
                            keel::format("lib/{}", ent.name),
                            keel::move(libBytes.value())
                        });
                        libField = keel::format("numkit_{}", tbName);
                        return false;
                    }
                }
                return true;
            }));
        }
    }

    const keel::String mfOut = buildManifestJson(
        outArt.name.as_ref(), outArt.version.as_ref(), outArt.description.as_ref(),
        outArt.author.as_ref(), outArt.license.as_ref(), outArt.platform.as_ref(),
        outArt.kind.as_ref(), libField.as_ref(), false, exportsList.as_ref(),
        outArt.examples.as_ref(), outArt.helpTopics.as_ref()
    );
    vfiles.push_back(VirtualFile{keel::String::from("manifest.json"), textToBytes(mfOut.as_ref())});
    return writeNkpkgArchive(outDir, vfiles, outArt);
}

bool writeRegistryFile(keel::StringRef outDir, keel::ArrayRef<BuiltArtifact> items)
{
    keel::String out;
    keel::json::WriteOptions opts{};
    opts.pretty = true;
    opts.indent_spaces = 2u;
    keel::json::Writer w(out, opts);

    w.begin_object();
    w.field("formatVersion", keel::u32{1u});
    w.key("packages");
    w.begin_array();
    for (keel::usize i = 0u; i < items.size(); ++i) {
        const BuiltArtifact &a = items[i];
        w.begin_object();
        w.field("name", a.name.as_ref());
        w.field("version", a.version.as_ref());
        w.field("description", a.description.as_ref());
        w.field("author", a.author.as_ref());
        w.field("license", a.license.as_ref());
        w.field("domain", a.domain.as_ref());
        w.field("kind", a.kind.as_ref());

        w.key("artifacts");
        w.begin_array();
        w.begin_object();
        w.field("platform", a.platform.as_ref());
        w.field("url", a.filename.as_ref());
        w.field("bytes", a.bytes);
        w.field("sha256", a.sha256.as_ref());
        w.end_object();
        w.end_array();

        if (!a.examples.empty()) {
            w.key("examples");
            w.begin_array();
            for (keel::usize k = 0u; k < a.examples.size(); ++k) {
                w.begin_object();
                w.field("path", a.examples[k].path.as_ref());
                w.field("title", a.examples[k].title.as_ref());
                w.field("domain", a.examples[k].domain.as_ref());
                w.end_object();
            }
            w.end_array();
        }
        if (!a.helpTopics.empty()) {
            w.key("helpTopics");
            w.begin_array();
            for (keel::usize k = 0u; k < a.helpTopics.size(); ++k) {
                w.string_value(a.helpTopics[k].as_ref());
            }
            w.end_array();
        }
        w.end_object();
    }
    w.end_array();
    w.end_object();
    w.finish();
    out.push_back('\n');

    return keel::fs_write_text(keel::path_join(outDir, "registry.json"), out.as_ref()).is_ok();
}

} // namespace

int main(int argc, char **argv)
{
    keel::StringRef repoRoot;
    keel::StringRef outDir;
    keel::StringRef binModulesDir;
    keel::StringRef platform = "any";

    for (keel::i32 i = 1; i < keel::as<keel::i32>(argc); ++i) {
        const keel::StringRef arg = argv[i];
        if (arg == "--repo-root" && i + 1 < keel::as<keel::i32>(argc)) {
            repoRoot = argv[++i];
        } else if (arg == "--out-dir" && i + 1 < keel::as<keel::i32>(argc)) {
            outDir = argv[++i];
        } else if (arg == "--bin-modules-dir" && i + 1 < keel::as<keel::i32>(argc)) {
            binModulesDir = argv[++i];
        } else if (arg == "--platform" && i + 1 < keel::as<keel::i32>(argc)) {
            platform = argv[++i];
        }
    }

    if (repoRoot.empty() || outDir.empty()) {
        keel::eprint("Usage: numkit_pack --repo-root <dir> --out-dir <dir> [--platform <tag>] [--bin-modules-dir <dir>]\n");
        return 1;
    }

    if (keel::fs_create_dirs(outDir).is_err()) {
        keel::eprint("numkit_pack: failed to create output directory '{}'\n", outDir);
        return 1;
    }

    keel::Array<BuiltArtifact> built;

    // 1. Graphics & App Designer UI resource bundles.
    {
        static constexpr keel::StringRef kGfxExamples[] = {"graphics_showcase.m", "graphics_stress_1m.m"};
        BuiltArtifact gfx;
        if (!packExampleResourceBundle(repoRoot, outDir, "graphics", "2D/3D Scientific Plotting & GPU Stress Showcases", kGfxExamples, gfx)) {
            keel::eprint("numkit_pack: failed packing graphics resource bundle\n");
            return 1;
        }
        built.push_back(keel::move(gfx));

        static constexpr keel::StringRef kUiExamples[] = {
            "dsp_filter_workbench_ui.m",
            "control_pid_simulator_ui.m",
            "sensor_fleet_telemetry_ui.m"
        };
        BuiltArtifact uiArt;
        if (!packExampleResourceBundle(repoRoot, outDir, "ui", "Interactive App Designer UI Workbenches (uifigure / uigridlayout)", kUiExamples, uiArt)) {
            keel::eprint("numkit_pack: failed packing ui resource bundle\n");
            return 1;
        }
        built.push_back(keel::move(uiArt));
    }

    // 2. Official domain toolboxes (`<tb>-<ver>-<platform>.nkpkg`).
    static constexpr keel::StringRef kToolboxes[] = {
        "signal", "control", "stats", "wavelet", "audio", "comm", "image", "cas"
    };
    for (keel::usize i = 0u; i < 8u; ++i) {
        const keel::String tbMf = keel::path_join(repoRoot, "modules", kToolboxes[i], "manifest.json");
        if (!keel::fs_is_file(tbMf.as_ref())) continue;
        BuiltArtifact art;
        if (!packOfficialToolbox(repoRoot, kToolboxes[i], platform, binModulesDir, outDir, art)) {
            keel::eprint("numkit_pack: failed packing toolbox '{}'\n", kToolboxes[i]);
            return 1;
        }
        built.push_back(keel::move(art));
    }

    // 3. Portable `platform: "any"` demo packages (`packaging/demo_packages/*`).
    const keel::String demosRoot = keel::path_join(repoRoot, "packaging", "demo_packages");
    if (keel::fs_is_dir(demosRoot.as_ref())) {
        keel::Array<keel::String> demoDirs;
        keel::discard(keel::fs_read_dir(demosRoot.as_ref(), [&](const keel::DirEntry &ent) {
            if (ent.is_dir && !ent.name.empty() && ent.name[0u] != '.') {
                demoDirs.push_back(keel::String::from(ent.full_path));
            }
            return true;
        }));
        keel::sort(demoDirs.begin(), demoDirs.end());
        for (keel::usize i = 0u; i < demoDirs.size(); ++i) {
            BuiltArtifact art;
            if (!packDemoFolderPackage(demoDirs[i].as_ref(), outDir, art)) {
                keel::eprint("numkit_pack: failed packing demo package '{}'\n", demoDirs[i]);
                return 1;
            }
            built.push_back(keel::move(art));
        }
    }

    if (!writeRegistryFile(outDir, built.as_ref())) {
        keel::eprint("numkit_pack: failed writing registry.json\n");
        return 1;
    }

    keel::print("numkit_pack: generated {} .nkpkg archive(s) and registry.json in {}\n",
                built.size(), outDir);
    return 0;
}
