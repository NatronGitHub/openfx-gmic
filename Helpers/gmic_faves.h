/*
 #
 #  File        : gmic_faves.h
 #
 #  Description : G'MIC-Qt's faves (gmic_qt_faves.json in G'MIC's folder): a filter with saved
 #                parameter values, read as G'MIC-Qt's FavesModelReader reads them (issue #185)
 #
 #  Licenses    : CeCILL-C or CeCILL v2.0, as gmic_parser.cpp
 #
*/

#ifndef GMIC_FAVES_H
#define GMIC_FAVES_H

#include <string>
#include <vector>

namespace gmic_ofx {

// A G'MIC-Qt fave: its entry of gmic_qt_faves.json (FavesModelWriter::faveToJsonObject)
struct Fave {
	std::string name;           // "Name", what G'MIC-Qt shows
	std::string originalName;   // "originalName", the name of its filter (EffectData::guiName)
	std::string command;        // "command", its filter's (EffectData::guiCommand)
	std::string previewCommand; // "preview", its filter's (EffectData::guiPreviewCommand)
	// "defaultParameters": one value per G'MIC argument of the filter, as a status gives them
	// (G'MIC-Qt's FilterParametersWidget::valueStringList)
	std::vector<std::string> values;
	// "defaultVisibilities": G'MIC-Qt's VisibilityState per G'MIC argument (-1: unspecified, 0:
	// hidden, 1: disabled, 2: visible, see ParamVisibility); may be empty
	std::vector<int> visibilities;
};

// The faves of the text of a gmic_qt_faves.json file, in file order, as G'MIC-Qt's
// FavesModelReader::loadFaves() takes them: the entries of the JSON array that are objects with a
// name and a command (the others are left out); a member of another type than expected is empty
// (a value that is not a string, a visibility that is not an integer: 0, QJsonValue's defaults).
// A UTF-8 byte-order mark is skipped, as Qt does. If the text is not a JSON array (a syntax error,
// another value, more than 64 MiB), no fave, and error says why; else error is empty. The reader
// is a minimal one of the plug-in's own (RFC 8259 JSON, UTF-8, nested at most 256 levels).
std::vector<Fave> parseFaves(const std::string& text, std::string& error);

}
#endif
