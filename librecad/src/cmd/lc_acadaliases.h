/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Alias da tastiera in stile AutoCAD (italiano e inglese).
** Si applicano sopra i comandi di LibreCAD: se un alias coincide con un
** comando esistente, vince il significato AutoCAD. Il file librecad.alias
** dell'utente resta comunque prioritario.
**
****************************************************************************/
#ifndef LC_ACADALIASES_H
#define LC_ACADALIASES_H

#include <initializer_list>
#include <utility>

#include "rs.h"

namespace lc_acad {

struct AliasGroup {
    RS2::ActionType action;
    std::initializer_list<const char*> names;
};

// Nomi in minuscolo: la riga di comando confronta anche ignorando le maiuscole.
inline const AliasGroup g_acadAliases[] = {
    // Disegno
    {RS2::ActionDrawLine,               {"linea", "l", "_line", "line"}},
    {RS2::ActionDrawPolyline,           {"plinea", "pl", "_pline", "pline"}},
    {RS2::ActionDrawCircleCenterPoint, {"cerchio", "c", "_circle", "circle"}},
    {RS2::ActionDrawArc3P,              {"arco", "ar", "_arc", "arc"}},
    {RS2::ActionDrawRectangle2Points,   {"rettangolo", "rettang", "rt", "_rectang", "rectang", "rec"}},
    {RS2::ActionDrawLinePolygonCenCor,  {"poligono", "pol", "_polygon", "polygon"}},
    {RS2::ActionDrawEllipseAxis,        {"ellisse", "el", "_ellipse", "ellipse"}},
    {RS2::ActionDrawSpline,             {"spline", "spl", "_spline"}},
    {RS2::ActionDrawPoint,              {"punto", "po", "pt", "_point"}},
    {RS2::ActionDrawText,               {"testo", "t", "ts", "te", "td", "dt", "_text", "_dtext"}},
    {RS2::ActionDrawMText,              {"testom", "tsm", "tstm", "mtesto", "_mtext", "mtext", "mt"}},
    {static_cast<RS2::ActionType>(RS2::ActionLast + 1), {"finestre", "finmult", "fm", "mv", "mview", "_mview", "vports", "_vports"}},
    {RS2::ActionDrawHatch,              {"tratteggio", "re", "ptr", "_hatch", "h"}},

    // Modifica
    {RS2::ActionModifyMove,        {"sposta", "s", "_move", "m"}},
    {RS2::ActionModifyCopyAcad,    {"copia", "cp", "_copy", "co"}},
    {RS2::ActionModifyRotate,      {"ruota", "ru", "_rotate", "ro"}},
    {RS2::ActionModifyScale,       {"scala", "ss", "_scale"}},
    {RS2::ActionModifyMirror,      {"specchio", "sp", "_mirror", "mi"}},
    {RS2::ActionModifyOffset,      {"offset", "of", "_offset"}},
    {RS2::ActionModifyTrim,        {"taglia", "ta", "_trim", "tr"}},
    {RS2::ActionModifyExtendAcad,  {"estendi", "es", "_extend", "ex"}},
    {RS2::ActionModifyRound,       {"raccordo", "ra", "_fillet", "f"}},
    {RS2::ActionModifyBevel,       {"cima", "cm", "_chamfer", "cha"}},
    {RS2::ActionModifyStretch,     {"stira", "sti", "_stretch"}},
    {RS2::ActionModifyTrimAmount,  {"allunga", "all", "_lengthen", "len"}},
    {RS2::ActionModifyDelete,      {"cancella", "ca", "_erase", "erase", "delete"}},
    {RS2::ActionBlocksExplode,     {"esplodi", "e", "_explode", "x"}},
    {RS2::ActionModifyCut,         {"spezza", "sz", "_break", "br"}},
    {RS2::ActionPolylineSegment,   {"unisci", "j", "_join"}},
    {RS2::ActionModifyEntity,      {"proprieta", "pr", "pro", "prop", "ch", "_properties"}},

    // Annulla / ripristina, viste
    {RS2::ActionEditUndo,   {"annulla", "u", "_undo", "_u"}},
    {RS2::ActionEditRedo,   {"ripristina", "_redo"}},
    {RS2::ActionZoomWindow, {"zoom", "z", "_zoom"}},
    {RS2::ActionZoomPan,    {"pan", "p", "_pan"}},
    {RS2::ActionZoomRedraw, {"rigen", "rg", "_regen"}},

    // Quote
    {RS2::ActionDimLinear,     {"dimlineare", "dli", "dimlin", "_dimlinear"}},
    {RS2::ActionDimAligned,    {"dimallineata", "dal", "dimall", "_dimaligned"}},
    {RS2::ActionDimAngular,    {"dimangolo", "dan", "dimang", "_dimangular"}},
    {RS2::ActionDimRadial,     {"dimraggio", "dra", "_dimradius"}},
    {RS2::ActionDimDiametric,  {"dimdiametro", "ddi", "dimdia", "_dimdiameter"}},
    {RS2::ActionDimContinue,   {"dimcontinua", "dco", "dimcont", "_dimcontinue"}},
    {RS2::ActionDimBaseline,   {"dimlbase", "dba", "dimlb", "_dimbaseline"}},
    {RS2::ActionDimOrdinate,   {"dimcoordinata", "dor", "dimcoor", "_dimordinate"}},
    {RS2::ActionDimArc,        {"arcoquota", "arq", "_dimarc"}},

    // Blocchi, informazioni, opzioni
    {RS2::ActionBlocksCreate,            {"blocco", "b", "_block"}},
    {RS2::ActionBlocksInsert,            {"inserisci", "i", "_insert"}},
    {RS2::ActionInfoDistPoint2Point,     {"distanza", "di", "dist", "_dist"}},
    {RS2::ActionInfoArea,                {"area", "aa", "_area"}},
    {RS2::ActionOptionsGeneral,          {"opzioni", "op", "_options"}},
};

} // namespace lc_acad

#endif // LC_ACADALIASES_H
