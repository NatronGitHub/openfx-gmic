// Lists the filters of a G'MIC filter file as the plug-in reads them (Helpers/gmic_parser.cpp,
// gmic_parse_multi), for renamed_ids.py: one line per filter, tab-separated: its plug-in
// identifier, its menu group, its G'MIC command and preview command (as written on its #@gui
// line), and the names and types of the parameters that a project saves ("name:type", separated
// by "|"): not the notes, links and separators, nor the parameters of G'MIC's split preview.
// usage: filter_ids <filter file (text)>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "gmic_parser.h"

int main(int argc, char** argv)
{
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s <G'MIC filter file>\n", argv[0]);
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "%s: cannot read %s\n", argv[0], argv[1]);
        return 2;
    }
    std::ostringstream content;
    content << in.rdbuf();
    for (const gmic_ofx::Filter& f : gmic_ofx::gmic_parse_multi(content.str())) {
        const gmic_ofx::EffectData& d = f.data;
        std::string params;
        for (const gmic_ofx::EffectParameter& p : d.param) {
            if (p.splitPreview || p.paramType == "note" || p.paramType == "link" || p.paramType == "separator") continue;
            params += (params.empty() ? "" : "|") + p.name + ":" + p.paramType;
        }
        std::cout << d.uniqueId << '\t' << d.category << '\t' << d.guiCommand << '\t' << d.guiPreviewCommand << '\t' << params << '\n';
    }
    return 0;
}
