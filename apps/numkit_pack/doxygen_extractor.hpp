// SPDX-License-Identifier: 0BSD
// apps/numkit_pack/doxygen_extractor.hpp — Extracts rich MATLAB-style signatures, summaries,
// parameters, and return docs from toolbox C++ Doxygen headers (`include/numkit/*.hpp`) and `src/module.cpp`.
#pragma once

#include <keel/array.h>
#include <keel/core.h>
#include <keel/format.h>
#include <keel/fs.h>
#include <keel/hash_map.h>
#include <keel/string.h>
#include <keel/utf8.h>

namespace numkit_pack_detail {

struct DocParam {
    keel::String name;
    keel::String desc;
};

struct ExtractedFuncDoc {
    keel::String summary;
    keel::String syntax;
    keel::Array<DocParam> params;
    keel::String returnDesc;
    keel::String outsSlice;
    bool isVoidNoOuts = false;
};

[[nodiscard]] inline bool isIdentCharDoc(char c) noexcept
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

[[nodiscard]] inline keel::String cleanDoxygenInline(keel::StringRef raw)
{
    keel::String out;
    out.reserve(raw.size());
    keel::usize i = 0u;
    while (i < raw.size()) {
        if (raw.substr(i).starts_with("@ref ")) {
            i += 5u;
            continue;
        }
        if (raw.substr(i).starts_with("\\p ") || raw.substr(i).starts_with("@p ")) {
            i += 3u;
            continue;
        }
        out.push_back(raw[i]);
        ++i;
    }
    return keel::String::from(out.as_ref().trim());
}

inline void parseHeaderDoxygenInto(
    keel::StringRef headerText,
    keel::HashMap<keel::String, ExtractedFuncDoc> &outDocs
)
{
    keel::String briefRaw;
    keel::Array<DocParam> params;
    keel::String outsSlice;
    keel::String returnDesc;
    bool hasDoxy = false;
    bool skipOverload = false;

    auto resetBlock = [&]() {
        briefRaw.clear();
        params.clear();
        outsSlice.clear();
        returnDesc.clear();
        hasDoxy = false;
        skipOverload = false;
    };

    keel::usize pos = 0u;
    while (pos < headerText.size()) {
        const keel::usize nl = headerText.find('\n', pos);
        const keel::usize end = (nl == keel::kInvalidIndex) ? headerText.size() : nl;
        const keel::StringRef line = headerText.substr(pos, end - pos).trim();
        pos = (nl == keel::kInvalidIndex) ? headerText.size() : (nl + 1u);

        if (line.starts_with("///")) {
            hasDoxy = true;
            const keel::StringRef body = line.substr(3u).trim();
            if (body.starts_with("@overload") || body.starts_with("\\overload")) {
                skipOverload = true;
            } else if (body.starts_with("@brief ")) {
                const keel::StringRef b = body.substr(7u).trim();
                if (b.starts_with("Typed multi-output")) {
                    skipOverload = true;
                } else {
                    briefRaw = keel::String::from(b);
                }
            } else if (body.starts_with("@param ")) {
                const keel::StringRef rest = body.substr(7u).trim();
                keel::usize sp = 0u;
                while (sp < rest.size() && rest[sp] != ' ' && rest[sp] != '\t') ++sp;
                const keel::StringRef pname = rest.substr(0u, sp);
                const keel::StringRef pdesc = rest.substr(sp).trim();
                if (pname == "outs") {
                    const keel::usize bt1 = pdesc.find('`');
                    const keel::usize bt2 = (bt1 != keel::kInvalidIndex) ? pdesc.find('`', bt1 + 1u) : keel::kInvalidIndex;
                    if (bt1 != keel::kInvalidIndex && bt2 != keel::kInvalidIndex && bt2 > bt1 + 1u) {
                        outsSlice = keel::String::from(pdesc.substr(bt1 + 1u, bt2 - bt1 - 1u));
                    }
                } else if (pname != "mr" && pname != "alloc" && pname != "ctx" && !pname.empty()) {
                    params.push_back(DocParam{
                        keel::String::from(pname),
                        cleanDoxygenInline(pdesc)
                    });
                }
            } else if (body.starts_with("@return ")) {
                const keel::StringRef r = body.substr(8u).trim();
                if (!r.starts_with("Primary output") && !r.starts_with("Structured")) {
                    returnDesc = cleanDoxygenInline(r);
                }
            }
            continue;
        }

        if (line.empty()) {
            resetBlock();
            continue;
        }
        if (line.starts_with("//") || line.starts_with("#")) {
            continue;
        }
        if (!hasDoxy) {
            continue;
        }
        if (line.starts_with("template")) {
            if (line.contains('{') || line.ends_with(";")) {
                resetBlock();
            }
            continue;
        }

        const keel::usize lparen = line.find('(');
        if (!skipOverload && !briefRaw.empty() && lparen != keel::kInvalidIndex &&
            !line.starts_with("class ") && !line.starts_with("struct ") && !line.starts_with("namespace ")) {
            keel::usize idEnd = lparen;
            while (idEnd > 0u && line[idEnd - 1u] == ' ') --idEnd;
            keel::usize idBeg = idEnd;
            while (idBeg > 0u && isIdentCharDoc(line[idBeg - 1u])) --idBeg;
            const keel::StringRef cppIdent = line.substr(idBeg, idEnd - idBeg);
            if (!cppIdent.empty() && cppIdent != "install" && outDocs.get(cppIdent) == nullptr) {
                ExtractedFuncDoc doc;
                const keel::StringRef br = briefRaw.as_ref();
                const keel::usize synOpen = br.find("(`");
                const keel::usize synClose = (synOpen != keel::kInvalidIndex)
                    ? br.find("`)", synOpen + 2u)
                    : keel::kInvalidIndex;
                if (synOpen != keel::kInvalidIndex && synClose != keel::kInvalidIndex) {
                    doc.summary = cleanDoxygenInline(br.substr(0u, synOpen));
                    const keel::StringRef rawSyn = br.substr(synOpen + 2u, synClose - (synOpen + 2u)).trim();
                    keel::String cleanSyn;
                    cleanSyn.reserve(rawSyn.size());
                    for (keel::usize k = 0u; k < rawSyn.size(); ++k) {
                        if (rawSyn[k] != '`') cleanSyn.push_back(rawSyn[k]);
                    }
                    doc.syntax = keel::String::from(cleanSyn.as_ref().trim());
                } else {
                    keel::StringRef cleanBr = br;
                    if (cleanBr.ends_with(".")) {
                        cleanBr = cleanBr.substr(0u, cleanBr.size() - 1u);
                    }
                    doc.summary = cleanDoxygenInline(cleanBr);
                }
                doc.params = keel::move(params);
                doc.outsSlice = keel::move(outsSlice);
                doc.returnDesc = keel::move(returnDesc);
                doc.isVoidNoOuts = line.contains("void ") && doc.outsSlice.empty();
                outDocs.put(keel::String::from(cppIdent), keel::move(doc));
            }
        }
        resetBlock();
    }
}

inline void scanModuleBindingsInto(
    keel::StringRef srcDir,
    keel::HashMap<keel::String, keel::String> &outMNameToCpp
)
{
    if (!keel::fs_is_dir(srcDir)) return;
    keel::discard(keel::fs_walk_dir(srcDir, [&](const keel::DirEntry &ent) {
        if (!ent.is_file) return true;
        const keel::StringRef ext = keel::path_extension(ent.name);
        if (!keel::ascii_equals_ignore_case(ext, ".cpp") &&
            !keel::ascii_equals_ignore_case(ext, ".hpp")) {
            return true;
        }
        auto txt = keel::fs_read_text(ent.full_path);
        if (txt.is_err()) return true;
        const keel::StringRef s = txt.value().as_ref();
        keel::usize pos = 0u;
        while (pos < s.size()) {
            const keel::usize nl = s.find('\n', pos);
            const keel::usize end = (nl == keel::kInvalidIndex) ? s.size() : nl;
            const keel::StringRef line = s.substr(pos, end - pos).trim();
            pos = (nl == keel::kInvalidIndex) ? s.size() : (nl + 1u);

            if (!line.starts_with("entry<\"") &&
                !line.starts_with("entryMulti<\"") &&
                !line.starts_with("entryMultiOpts<\"")) {
                continue;
            }
            const keel::usize q1 = line.find('"');
            const keel::usize q2 = (q1 != keel::kInvalidIndex) ? line.find('"', q1 + 1u) : keel::kInvalidIndex;
            const keel::usize amp = (q2 != keel::kInvalidIndex) ? line.find('&', q2 + 1u) : keel::kInvalidIndex;
            if (q1 == keel::kInvalidIndex || q2 == keel::kInvalidIndex || amp == keel::kInvalidIndex) {
                continue;
            }
            const keel::StringRef mName = line.substr(q1 + 1u, q2 - q1 - 1u);
            keel::usize symEnd = amp + 1u;
            while (symEnd < line.size() && (isIdentCharDoc(line[symEnd]) || line[symEnd] == ':')) {
                ++symEnd;
            }
            keel::StringRef cppSym = line.substr(amp + 1u, symEnd - (amp + 1u));
            const keel::usize lastColon = cppSym.rfind(':');
            if (lastColon != keel::kInvalidIndex && lastColon + 1u < cppSym.size()) {
                cppSym = cppSym.substr(lastColon + 1u);
            }
            if (!mName.empty() && !cppSym.empty()) {
                outMNameToCpp.put(keel::String::from(mName), keel::String::from(cppSym));
            }
        }
        return true;
    }));
}

class ToolboxDocExtractor {
public:
    ToolboxDocExtractor(keel::StringRef repoRoot, keel::StringRef tbName)
    {
        const keel::String tbDir = keel::path_join(repoRoot, "modules", tbName);
        scanModuleBindingsInto(keel::path_join(tbDir, "src").as_ref(), mToCpp_);
        scanIncludeTree(keel::path_join(tbDir, "include").as_ref());
        if (tbName == "signal") {
            scanIncludeTree(keel::path_join(repoRoot, "modules", "dsp", "include").as_ref());
        }
    }

    [[nodiscard]] keel::String buildMarkdownDoc(
        keel::StringRef fnName,
        keel::StringRef tbName,
        keel::StringRef tbDescription
    ) const
    {
        keel::StringRef lookupIdent = fnName;
        if (const keel::String *mapped = mToCpp_.get(fnName)) {
            lookupIdent = mapped->as_ref();
        }
        const ExtractedFuncDoc *doc = docs_.get(lookupIdent);
        if (doc == nullptr && lookupIdent != fnName) {
            doc = docs_.get(fnName);
        }

        if (doc == nullptr || doc->summary.empty()) {
            return keel::format(
                "# {} ({} toolbox)\n"
                "Syntax: y = {}(...)\n\n"
                "Function provided by the NumKit {} ({}).\n",
                fnName, tbName, fnName, tbDescription, tbName
            );
        }

        keel::String syntax = doc->syntax.clone();
        if (syntax.empty()) {
            keel::String argsList;
            for (keel::usize i = 0u; i < doc->params.size(); ++i) {
                if (i > 0u) argsList.append(", ");
                const keel::StringRef pn = doc->params[i].name.as_ref();
                if (pn == "opts" || pn == "args") {
                    argsList.append("...");
                } else {
                    argsList.append(pn);
                }
            }
            if (!doc->outsSlice.empty()) {
                syntax = keel::format("{} = {}({})", doc->outsSlice, fnName, argsList);
            } else if (doc->isVoidNoOuts) {
                syntax = keel::format("{}({})", fnName, argsList);
            } else {
                syntax = keel::format("y = {}({})", fnName, argsList);
            }
        }

        keel::String md = keel::format(
            "# {}\n"
            "Syntax: {}\n\n"
            "Toolbox: {} ({})\n",
            doc->summary, syntax, tbDescription, tbName
        );
        if (!doc->params.empty()) {
            md.append("\nParameters:\n");
            for (keel::usize i = 0u; i < doc->params.size(); ++i) {
                keel::format_into(md, "- {}: {}\n", doc->params[i].name, doc->params[i].desc);
            }
        }
        if (!doc->returnDesc.empty()) {
            keel::format_into(md, "\nReturns: {}\n", doc->returnDesc);
        }
        return md;
    }

private:
    void scanIncludeTree(keel::StringRef incDir)
    {
        if (!keel::fs_is_dir(incDir)) return;
        keel::discard(keel::fs_walk_dir(incDir, [&](const keel::DirEntry &ent) {
            if (!ent.is_file) return true;
            if (!keel::ascii_equals_ignore_case(keel::path_extension(ent.name), ".hpp")) {
                return true;
            }
            if (auto txt = keel::fs_read_text(ent.full_path); txt.is_ok()) {
                parseHeaderDoxygenInto(txt.value().as_ref(), docs_);
            }
            return true;
        }));
    }

    keel::HashMap<keel::String, keel::String> mToCpp_;
    keel::HashMap<keel::String, ExtractedFuncDoc> docs_;
};

} // namespace numkit_pack_detail
