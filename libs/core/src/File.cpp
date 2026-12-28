#include "twintailor/core/File.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string_view>
#include <system_error>
#include <thread>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "twintailor/core/Avatar.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Measurement.h"
#include "twintailor/core/Operations.h"
#include "twintailor/core/Units.h"
#include "internal/DocumentAccess.h"
#include "internal/ExprNode.h"
#include "internal/FieldAccess.h"
#include "internal/ReadNumber.h"

namespace twintailor {

namespace {

// A file's first line is what wrote it and the version of its format, as
// "twintailor 5". From version 2 on the last line is lastLine: a file without it
// has lost its end. From version 3 on a seam is its stretches; before, it was
// one whole edge to another. From version 4 on a point says how its place is
// measured and has an offset; before, it was at a share of its edge, on it. From
// version 5 on a pattern may have several fabrics, each with a name and colours.
// Older versions are read as they are.
constexpr std::string_view programWord = "twintailor";
constexpr long long formatVersion = 5;
constexpr std::string_view lastLine = "end";

// The operation types by the names they have in a file, in OpData's order.
// A name, once released, must keep meaning the same type.
constexpr std::array<std::string_view, std::variant_size_v<OpData>> typeNames = {
    "Rect",   "Circle",      "RingSector", "Instance", "Offcut",    "Curve",         "Bezier", "Line",   "LineBetween", "Cut",
    "Mirror", "AdjustPoint", "AddPoint",   "Scale",    "SetLength", "SetLineLength", "Pleats", "Crease", "Dart",
};
// Units by their names in a file, in Unit's order; never renamed once released.
constexpr std::array<std::string_view, 4> unitNames = {"length", "angle", "fraction", "none"};
static_assert(std::to_underlying(Unit::None) == 3);
// How a tape lies, by its names in a file, in TapeLie's order; never renamed once released.
constexpr std::array<std::string_view, 3> lieNames = {"level", "across", "along"};
static_assert(std::to_underlying(TapeLie::Along) == 2);
// Axes by their names in a file, in Axis's order; never renamed once released.
constexpr std::array<std::string_view, 6> axisNames = {"x", "y", "z", "-x", "-y", "-z"};
static_assert(std::to_underlying(Axis::MinusZ) == 5);

static_assert(std::is_same_v<std::variant_alternative_t<0, OpData>, Rect>);
static_assert(std::is_same_v<std::variant_alternative_t<4, OpData>, Offcut>);
static_assert(std::is_same_v<std::variant_alternative_t<9, OpData>, Cut>);
static_assert(std::is_same_v<std::variant_alternative_t<11, OpData>, AdjustPoint>);
static_assert(std::is_same_v<std::variant_alternative_t<12, OpData>, AddPoint>);
static_assert(std::is_same_v<std::variant_alternative_t<13, OpData>, Scale>);
static_assert(std::is_same_v<std::variant_alternative_t<14, OpData>, SetLength>);
static_assert(std::is_same_v<std::variant_alternative_t<15, OpData>, SetLineLength>);
static_assert(std::is_same_v<std::variant_alternative_t<16, OpData>, Pleats>);
static_assert(std::is_same_v<std::variant_alternative_t<17, OpData>, Crease>);
static_assert(std::is_same_v<std::variant_alternative_t<18, OpData>, Dart>);

// A dart as it was saved before it had a height, its values in that order: where, width, depth (to the tip,
// from the edge or from the widest place), bow, and inside the panel from edge, tail and lean. The tip and
// the tail stay where they were: the height is both distances, and what one has more than the other is
// the tip's or the tail's own.
Dart dartOfDepthAndTail(const std::vector<Expr>& saved) {
    Dart dart{.at = {{}, saved[0]}, .width = saved[1], .bow = saved[3]};
    const auto plain = [](const Expr& a, const Expr& b, auto how) {
        return asNumber(a) && asNumber(b) ? Expr(how(*asNumber(a), *asNumber(b))) : how(a, b);
    };
    if (saved.size() < 7) {
        dart.height = saved[2];
        return dart;
    }
    dart.fromEdge = saved[4];
    dart.lean = saved[6];
    const Expr& depth = saved[2];
    const Expr& tail = saved[5];
    dart.height = plain(depth, tail, [](const auto& a, const auto& b) { return a + b; });
    dart.depth = plain(depth, tail, [](const auto& a, const auto& b) { return (a - b) / 2.0; });
    dart.tail = plain(tail, depth, [](const auto& a, const auto& b) { return (a - b) / 2.0; });
    return dart;
}

// What an operation holds besides formulas and references: one number each, a dart two.
// Written as extras() gives them, read back by setExtras().
std::vector<long long> extras(const OpData& data) {
    if (const Instance* instance = std::get_if<Instance>(&data)) {
        return {instance->mirrored ? 1 : 0, instance->exact ? 1 : 0};
    }
    if (const Offcut* offcut = std::get_if<Offcut>(&data)) {
        return {static_cast<long long>(OpId(offcut->of).value)};
    }
    if (const Cut* cut = std::get_if<Cut>(&data)) {
        return {cut->keep == Cut::Side::Right ? 1 : 0};
    }
    if (const Mirror* mirror = std::get_if<Mirror>(&data)) {
        return {mirror->appliedLast ? 1 : 0};
    }
    if (const SetLength* set = std::get_if<SetLength>(&data)) {
        return {static_cast<long long>(set->keeping)};
    }
    if (const SetLineLength* set = std::get_if<SetLineLength>(&data)) {
        return {static_cast<long long>(set->keeping)};
    }
    if (const Pleats* pleats = std::get_if<Pleats>(&data)) {
        return {static_cast<long long>(pleats->kind)};
    }
    if (const AddPoint* point = std::get_if<AddPoint>(&data)) {
        return {static_cast<long long>(point->measured)};
    }
    if (const Dart* dart = std::get_if<Dart>(&data)) {
        return {static_cast<long long>(dart->measured), static_cast<long long>(dart->legs)};
    }
    return {};
}
bool setExtras(OpData& data,
               const std::vector<long long>& values) {
    // A point saved without how its place is measured is at a share of its edge.
    if (std::holds_alternative<AddPoint>(data) && values.empty()) {
        return true;
    }
    const std::size_t wanted = extras(data).size();
    if (values.size() != wanted) {
        return false;
    }
    if (auto* point = std::get_if<AddPoint>(&data)) {
        if (values[0] < 0 || values[0] > static_cast<long long>(AddPoint::Measured::FromEnd)) {
            return false;  // not a way of measuring we know
        }
        point->measured = static_cast<AddPoint::Measured>(values[0]);
    }
    if (Dart* dart = std::get_if<Dart>(&data)) {
        if (values[0] < 0 || values[0] > static_cast<long long>(AddPoint::Measured::FromEnd)) {
            return false;  // not a way of measuring we know
        }
        if (values[1] < 0 || values[1] > static_cast<long long>(Dart::Legs::Convex)) {
            return false;  // not a kind of leg we know
        }
        dart->measured = static_cast<AddPoint::Measured>(values[0]);
        dart->legs = static_cast<Dart::Legs>(values[1]);
    }
    if (auto* instance = std::get_if<Instance>(&data)) {
        instance->mirrored = values[0] != 0;
        instance->exact = values[1] != 0;
    }
    if (auto* offcut = std::get_if<Offcut>(&data)) {
        offcut->of = OpRef<Cut>(OpId{static_cast<uint32_t>(values[0])});
    }
    if (Cut* cut = std::get_if<Cut>(&data)) {
        cut->keep = values[0] != 0 ? Cut::Side::Right : Cut::Side::Left;
    }
    if (auto* mirror = std::get_if<Mirror>(&data)) {
        mirror->appliedLast = values[0] != 0;
    }
    if (auto* set = std::get_if<SetLength>(&data)) {
        if (values[0] < 0 || values[0] > static_cast<long long>(SetLength::Keeping::End)) {
            return false;  // not a way of keeping we know
        }
        set->keeping = static_cast<SetLength::Keeping>(values[0]);
    }
    if (auto* set = std::get_if<SetLineLength>(&data)) {
        if (values[0] < 0 || values[0] > static_cast<long long>(SetLength::Keeping::End)) {
            return false;
        }
        set->keeping = static_cast<SetLength::Keeping>(values[0]);
    }
    if (auto* pleats = std::get_if<Pleats>(&data)) {
        if (values[0] < 0 || values[0] > static_cast<long long>(Pleats::Kind::InvertedBox)) {
            return false;  // not a kind of pleat we know
        }
        pleats->kind = static_cast<Pleats::Kind>(values[0]);
    }
    return true;
}

using Kind = ExprNode::Kind;

// Appends to `out`, as std::format writes it: {} gives a number as the shortest
// text that reads back as the same one, which every number in a file is.
template <class... Values>
void add(std::string& out,
         std::format_string<Values...> format,
         Values&&... values) {
    std::format_to(std::back_inserter(out), format, std::forward<Values>(values)...);
}

std::string quoted(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
        }
        if (c == '\n') {
            out += "\\n";
        } else {
            out += c;
        }
    }
    return out + "\"";
}

// A formula in prefix form: "+ p 3 n 1.5" is parameter 3 plus 1.5.
void write(std::string& out,
           const ExprNode& node) {
    switch (node.kind) {
    case Kind::Number: add(out, " n {}", node.number); return;
    case Kind::Parameter: add(out, " p {}", node.parameter.value); return;
    case Kind::Measurement: add(out, " m {}", node.measurement.value); return;
    case Kind::Add: out += " +"; break;
    case Kind::Subtract: out += " -"; break;
    case Kind::Multiply: out += " *"; break;
    case Kind::Divide: out += " /"; break;
    case Kind::Negate: out += " neg"; break;
    case Kind::Min: out += " min"; break;
    case Kind::Max: out += " max"; break;
    case Kind::Abs: out += " abs"; break;
    }
    if (node.a) {
        write(out, *node.a);
    }
    if (node.b) {
        write(out, *node.b);
    }
}
void write(std::string& out,
           const Expr& expr) {
    write(out, ExprAccess::node(expr));
}

void writeVia(std::string& out,
              const std::vector<OpId>& via) {
    add(out, " {}", via.size());
    for (OpId op : via) {
        add(out, " {}", op.value);
    }
}
void write(std::string& out,
           const EdgeRef& edge) {
    add(out, " e {} {}", edge.op.value, edge.role);
    writeVia(out, edge.via);
}
void write(std::string& out,
           const Reference& reference) {
    if (const EdgeRef* edge = std::get_if<EdgeRef>(&reference)) {
        write(out, *edge);
    } else if (const CornerRef* corner = std::get_if<CornerRef>(&reference)) {
        add(out, " c {} {}", corner->op.value, corner->role);
        writeVia(out, corner->via);
    } else if (const LineRef* line = std::get_if<LineRef>(&reference)) {
        if (line->fold == 0) {
            add(out, " l {}", line->op.value);
        } else {
            add(out, " f {} {}", line->op.value, line->fold);
        }
    } else {
        add(out, " P {}", std::get<PanelId>(reference).value);
    }
}

// The avatar's lines come last: its name and how many points and triangles
// follow, how its file was read (only if not as it was), then a line for each
// point and triangle.
void write(std::string& out,
           const Avatar& avatar) {
    add(out, "avatar {} {} {}\n", quoted(avatar.name), avatar.surface.points.size(), avatar.surface.triangles.size());
    if (const AvatarImport& as = avatar.readAs; as != AvatarImport{}) {
        add(out, "import {} {} {} {} {} {} {}\n", as.unit, as.rescale, axisNames[std::to_underlying(as.up)],
            axisNames[std::to_underlying(as.facing)], as.moved.x, as.moved.y, as.moved.z);
    }
    for (const Vec3& p : avatar.surface.points) {
        add(out, "v {} {} {}\n", p.x, p.y, p.z);
    }
    for (const auto& [a, b, c] : avatar.surface.triangles) {
        add(out, "t {} {} {}\n", a, b, c);
    }
}

// How the scene was left: a line for each thing deactivated ("frozen", the word
// files have had for it), frozen ("still") or hidden, then the
// drape: how many panels' cloth follows, "eager" and SavedDrape::eagerness if
// that is not 1, "pushed" and SavedDrape::pushedOut once cloth was pushed out, "searched" and SavedDrape::searchedWithin if that is known,
// "parts" and SavedDrape::lookedForParts if one is not 0,
// and for each panel its anchor, how many particles (flat u v, space x y z) and
// triangles, "draped" if it has hung, "eager" and DrapedPanel::eagernessOfParts
// if that is not 1, "least" and DrapedPanel::leastOfParts if that is known, "with" and DrapedPanel::goesWith if it goes
// with one, then a line for each, one for how fast
// each particle goes ("s") and one for where it was when near cloth was last
// searched for and how much further round it ("n"), and one for each that was stopped ("r"), and one for where each was
// when the skin under the cloth was last looked for ("k"): without them the cloth would slip when it is played on.
void write(std::string& out,
           const SceneState& state) {
    for (PanelId panel : state.inactive) {
        add(out, "frozen {}\n", panel.value);
    }
    for (PanelId panel : state.frozen) {
        add(out, "still {}\n", panel.value);
    }
    for (PanelId panel : state.hidden) {
        add(out, "hidden {}\n", panel.value);
    }
    for (SeamId seam : state.hiddenSeams) {
        add(out, "hiddenseam {}\n", seam.value);
    }
    for (MeasurementId measurement : state.hiddenMeasurements) {
        add(out, "hiddenmeasure {}\n", measurement.value);
    }
    if (state.bodyHidden) {
        out += "body hidden\n";
    }
    if (state.bodySeeThrough) {
        out += "body seethrough\n";
    }
    if (state.ground != Ground{}) {
        add(out, "ground {} {}\n", state.ground.on ? "on" : "off", state.ground.height);
    }
    if (!state.drape) {
        return;
    }
    add(out, "drape {} {:d} {}", state.drape->time, state.drape->sewing, state.drape->panels.size());
    if (state.drape->eagerness != 1.0) {
        add(out, " eager {}", state.drape->eagerness);
    }
    if (const PushedOut& pushed = state.drape->pushedOut; pushed != PushedOut{} || state.drape->eagerness != 1.0) {
        add(out, " pushed {} {} {} {} {} {}", pushed.between, pushed.fewest[0], pushed.fewest[1], pushed.inVain[0], pushed.inVain[1],
            pushed.leftSome);
    }
    if (state.drape->searchedWithin > 0.0) {
        add(out, " searched {}", state.drape->searchedWithin);
    }
    if (const auto& [inVain, since, together] = state.drape->lookedForParts; inVain != 0 || since != 0 || together != 0) {
        add(out, " parts {} {} {}", inVain, since, together);
    }
    out += '\n';
    for (const DrapedPanel& cloth : state.drape->panels) {
        const std::size_t particles = std::min(cloth.flat.size(), cloth.at.size());
        add(out, "cloth {} {} {} {} {}", cloth.panel.value, cloth.anchor.x, cloth.anchor.y, particles, cloth.triangles.size());
        if (cloth.draped) {
            out += " draped";
        }
        if (cloth.eagernessOfParts != 1.0) {
            add(out, " eager {}", cloth.eagernessOfParts);
        }
        if (cloth.leastOfParts) {
            add(out, " least {}", *cloth.leastOfParts);
        }
        if (cloth.goesWith) {
            add(out, " with {}", cloth.goesWith->value);
        }
        out += '\n';
        for (std::size_t i = 0; i < particles; ++i) {
            add(out, "d {} {} {} {} {}\n", cloth.flat[i].x, cloth.flat[i].y, cloth.at[i].x, cloth.at[i].y, cloth.at[i].z);
        }
        for (const auto& [a, b, c] : cloth.triangles) {
            add(out, "f {} {} {}\n", a, b, c);
        }
        if (cloth.speed.size() == particles) {
            for (const Vec3& speed : cloth.speed) {
                add(out, "s {} {} {}\n", speed.x, speed.y, speed.z);
            }
        }
        if (cloth.searchedAt.size() == particles) {
            for (const auto& [at, further] : cloth.searchedAt) {
                add(out, "n {} {} {} {}\n", at.x, at.y, at.z, further);
            }
        }
        for (const auto& [particle, asked] : cloth.stopped) {
            add(out, "r {} {} {} {}\n", particle, asked.x, asked.y, asked.z);
        }
        if (cloth.skinFoundAt.size() == particles) {
            for (const Vec3& at : cloth.skinFoundAt) {
                add(out, "k {} {} {}\n", at.x, at.y, at.z);
            }
        }
    }
}

}  // namespace

std::string toText(const Document& doc,
                   const SceneState& state) {
    std::string out = std::format("{} {}\nnext {}\n", programWord, formatVersion, DocumentAccess::nextId(doc));
    for (Param id : doc.parameters()) {
        const Parameter& parameter = doc.get(id);
        add(out, "parameter {} {}", id.value, quoted(parameter.name));
        write(out, parameter.value);
        // A length says nothing: it is what a parameter is unless told.
        if (parameter.unit != Unit::Length) {
            add(out, " unit {}", unitNames[std::to_underlying(parameter.unit)]);
        }
        out += '\n';
    }
    // The one fabric of a new document says nothing.
    if (const std::vector<FabricId> fabrics = doc.fabrics(); fabrics != std::vector{FabricId{}} || doc.get(fabrics.front()) != Fabric{}) {
        for (FabricId id : fabrics) {
            const Fabric& fabric = doc.get(id);
            add(out, "fabric {} {} {} {} {} {}", id.value, quoted(fabric.name), fabric.thickness, fabric.front.red, fabric.front.green,
                fabric.front.blue);
            if (fabric.back) {
                add(out, " back {} {} {}", fabric.back->red, fabric.back->green, fabric.back->blue);
            }
            add(out, " physics {} {} {}", fabric.weight, fabric.stiffnessWarp, fabric.friction);
            if (fabric.stiffnessWeft != fabric.stiffnessWarp) {
                add(out, " weft {}", fabric.stiffnessWeft);
            }
            add(out, " stretch {} {} {}", fabric.stretchWarp, fabric.stretchWeft, fabric.stretchBias);
            add(out, " damping {}", fabric.damping);
            out += '\n';
        }
    }
    for (PanelId id : doc.panels()) {
        const Panel& panel = doc.get(id);
        add(out, "panel {} {} {:d} {} {} {}", id.value, quoted(panel.name), panel.construction, panel.at.x, panel.at.y, panel.angle);
        if (panel.particleDistance) {
            add(out, " {}", *panel.particleDistance);
        }
        out += '\n';
        if (const Arrangement& in = panel.arrangement; in.placed) {
            add(out, "arrange {} {} {} {} {} {} {}", in.at.x, in.at.y, in.at.z, in.turn, in.tilt, in.roll, in.wrap);
            if (in.anchor) {
                add(out, " {} {}", in.anchor->x, in.anchor->y);
            }
            out += '\n';
        }
        // Next to the body says nothing: it is what a panel is unless told.
        if (panel.wearOrder != 0) {
            add(out, "worn {}\n", panel.wearOrder);
        }
        if (panel.fabric) {
            add(out, "panelfabric {}\n", panel.fabric->value);
        }
        if (panel.grain) {
            add(out, "grain {}\n", *panel.grain);
        }
        for (OpId op : doc.operations(id)) {
            const OpData& data = doc.get(op);
            add(out, "op {} {} {:d}", op.value, typeNames[data.index()], doc.enabled(op));
            const std::vector<Field> formulas = fields(data);
            add(out, " {}", formulas.size());
            for (const Field& field : formulas) {
                write(out, field.value);
            }
            const std::vector<ReferenceField> slots = references(data);
            add(out, " {}", slots.size());
            for (const ReferenceField& slot : slots) {
                write(out, slot.value);
            }
            const std::vector<long long> more = extras(data);
            add(out, " {}", more.size());
            for (long long value : more) {
                add(out, " {}", value);
            }
            // A layer with no name of its own says nothing: it is called by its kind.
            if (const std::string& name = doc.name(op); !name.empty()) {
                add(out, " {}", quoted(name));
            }
            out += '\n';
        }
    }
    for (SeamId id : doc.seams()) {
        // Each side: how many stretches, then each as its panel, where it starts and ends, and which way it runs.
        const Seam& seam = doc.get(id);
        add(out, "seam {}", id.value);
        for (const std::vector<SeamStretch>* side : {&seam.a, &seam.b}) {
            add(out, " {}", side->size());
            for (const SeamStretch& stretch : *side) {
                add(out, " {}", stretch.panel.value);
                write(out, stretch.from.edge);
                add(out, " {}", stretch.from.at);
                write(out, stretch.to.edge);
                add(out, " {} {:d}", stretch.to.at, stretch.forwards);
            }
        }
        if (seam.fold != 0.0) {
            add(out, " fold {}", seam.fold);
        }
        if (seam.opens != 0.0) {
            add(out, " opens {}", seam.opens);
        }
        if (seam.hold != 1.0) {
            add(out, " hold {}", seam.hold);
        }
        out += seam.on ? "\n" : " off\n";
    }
    // A measurement that is to be placed again has no triangle.
    for (MeasurementId id : doc.measurements()) {
        const Measurement& measured = doc.get(id);
        add(out, "measure {} {} {} {}", id.value, quoted(measured.name), lieNames[std::to_underlying(measured.lie)], measured.length);
        for (const SurfaceSpot& spot : measured.spots) {
            add(out, " {} {} {}", spot.triangle, spot.u, spot.v);
        }
        out += '\n';
        if (measured.ease != 0.0) {
            add(out, "ease {} {} {:d}\n", id.value, measured.ease, measured.easeInPercent);
        }
    }
    write(out, state);
    if (doc.avatar()) {
        write(out, *doc.avatar());
    }
    add(out, "{}\n", lastLine);
    return out;
}

//----------------------------------------------------------------------------
// Reading a document and its scene from the text written above.

namespace {

template <std::size_t... I>
OpData emptyOperation(std::size_t index,
                      std::index_sequence<I...>) {
    OpData made;
    (void)((index == I ? (made.emplace<I>(), true) : false) || ...);
    return made;
}
// Where `name` is among `names`: which type, unit or axis a file means by it.
template <std::size_t N>
std::optional<std::size_t> placeOf(const std::array<std::string_view, N>& names,
                                   std::string_view name) {
    const auto found = std::ranges::find(names, name);
    if (found == names.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(found - names.begin());
}

struct Problem {
    std::string message;
};

// One line's words. A quoted word may hold spaces.
class Words {
public:
    explicit Words(std::string_view line) : m_line(line) {}

    bool done() {
        skipSpaces();
        return m_at >= m_line.size();
    }
    std::string word() {
        skipSpaces();
        if (m_at >= m_line.size()) {
            throw Problem{"the line ends too soon"};
        }
        std::string out;
        if (m_line[m_at] == '"') {
            ++m_at;
            while (true) {
                if (m_at >= m_line.size()) {
                    throw Problem{"a name's closing quote is missing"};
                }
                const char c = m_line[m_at++];
                if (c == '"') {
                    break;
                }
                if (c == '\\' && m_at < m_line.size()) {
                    const char next = m_line[m_at++];
                    out += next == 'n' ? '\n' : next;
                } else {
                    out += c;
                }
            }
            return out;
        }
        while (m_at < m_line.size() && m_line[m_at] != ' ' && m_line[m_at] != '\t') {
            out += m_line[m_at++];
        }
        return out;
    }
    long long whole() {
        const std::string text = word();
        if (const std::optional<long long> value = readNumber<long long>(text)) {
            return *value;
        }
        throw Problem{std::format("\"{}\" should be a whole number", text)};
    }
    uint32_t id() { return idFrom(1, "an id is out of range"); }
    // The id a reference names: 0 while nothing is chosen.
    uint32_t chosen() { return idFrom(0, "a reference is out of range"); }
    std::size_t count(std::size_t most = 1000) {
        const long long value = whole();
        if (value < 0 || std::cmp_greater(value, most)) {
            throw Problem{"a count is out of range"};
        }
        return static_cast<std::size_t>(value);
    }
    // A number: every one in a file is a real one, so "nan" and "inf" are not.
    double real() {
        const std::string text = word();
        if (const std::optional<double> value = readNumber<double>(text); value && std::isfinite(*value)) {
            return *value;
        }
        throw Problem{std::format("\"{}\" should be a number", text)};
    }
    // Points, as their numbers in turn. (Braces read them in the order written.)
    Vec2 vec2() { return {real(), real()}; }
    Vec3 vec3() { return {real(), real(), real()}; }
    // The window writes none outside these, so one that is has been damaged.
    double particleDistance() {
        const double value = real();
        if (value < finestParticleDistance || value > coarsestParticleDistance) {
            throw Problem{
                std::format("the particle distance must be between {:g} and {:g} cm", finestParticleDistance, coarsestParticleDistance)};
        }
        return value;
    }

private:
    uint32_t idFrom(long long least,
                    const char* otherwise) {
        const long long value = whole();
        if (value < least || value > 4000000000LL) {
            throw Problem{otherwise};
        }
        return static_cast<uint32_t>(value);
    }
    void skipSpaces() {
        while (m_at < m_line.size() && (m_line[m_at] == ' ' || m_line[m_at] == '\t')) {
            ++m_at;
        }
    }
    std::string_view m_line;
    std::size_t m_at = 0;
};

// How many steps deep a formula in a file may go. A typed one is far shallower
// (Text.cpp), which leaves room for what the program builds around one. A
// deeper one is damage, and reading it could run out of stack.
constexpr int deepestFormula = 1000;

Expr readExpr(Words& words,
              int depth = 0) {
    if (depth > deepestFormula) {
        throw Problem{"a formula is nested too deeply"};
    }
    const std::string head = words.word();
    if (head == "n") {
        return {words.real()};
    }
    if (head == "p") {
        return Expr(Param{words.id()});
    }
    if (head == "m") {
        return Expr(MeasurementId{words.id()});
    }
    const auto next = [&] { return readExpr(words, depth + 1); };
    if (head == "neg") {
        return ExprAccess::make(ExprNode{Kind::Negate, 0.0, {}, ExprAccess::share(next()), nullptr});
    }
    if (head == "abs") {
        return abs(next());
    }
    const Expr a = next();
    const Expr b = next();
    if (head == "+") {
        return a + b;
    }
    if (head == "-") {
        return a - b;
    }
    if (head == "*") {
        return a * b;
    }
    if (head == "/") {
        return a / b;
    }
    if (head == "min") {
        return min(a, b);
    }
    if (head == "max") {
        return max(a, b);
    }
    throw Problem{std::format("\"{}\" is not part of a formula", head)};
}

std::vector<OpId> readVia(Words& words) {
    std::vector<OpId> via(words.count());
    for (OpId& op : via) {
        op = OpId{words.id()};
    }
    return via;
}
Reference readReference(Words& words) {
    const std::string kind = words.word();
    const uint32_t target = words.chosen();
    if (kind == "e" || kind == "c") {
        const long long role = words.whole();
        if (role < 0 || role > 65535) {
            throw Problem{"a reference is out of range"};
        }
        std::vector<OpId> via = readVia(words);
        if (kind == "e") {
            return EdgeRef{OpId{target}, static_cast<uint16_t>(role), std::move(via)};
        }
        return CornerRef{OpId{target}, static_cast<uint16_t>(role), std::move(via)};
    }
    if (kind == "l") {
        return LineRef{OpId{target}};
    }
    if (kind == "f") {
        const long long fold = words.whole();
        if (fold < 1 || fold > 65535) {
            throw Problem{"a reference is out of range"};
        }
        return LineRef{OpId{target}, static_cast<uint16_t>(fold)};
    }
    if (kind == "P") {
        return PanelId{target};
    }
    throw Problem{std::format("\"{}\" is not a kind of reference", kind)};
}
EdgeRef readEdge(Words& words) {
    const Reference reference = readReference(words);
    if (const EdgeRef* edge = std::get_if<EdgeRef>(&reference)) {
        return *edge;
    }
    throw Problem{"an edge was expected"};
}

// An avatar as far as it has been read.
struct ReadingAvatar {
    std::shared_ptr<Avatar> avatar;
    std::size_t points = 0, triangles = 0;  // how many its first line announces
    std::size_t line = 0;                   // that line
    bool imported = false;                  // its "import" line has come
};

Axis readAxis(Words& words) {
    const std::string name = words.word();
    if (const std::optional<std::size_t> place = placeOf(axisNames, name)) {
        return static_cast<Axis>(*place);
    }
    throw Problem{std::format("\"{}\" is not an axis", name)};
}

// What follows "import": the unit and the rescale, the axes that became y and
// +z, and the shift.
AvatarImport readImport(Words& words) {
    AvatarImport as;
    as.unit = words.real();
    if (as.unit <= 0.0) {
        throw Problem{"the unit of the avatar's file must be above 0"};
    }
    as.rescale = words.real();
    if (as.rescale <= 0.0) {
        throw Problem{"the avatar's scale must be above 0"};
    }
    as.up = readAxis(words);
    as.facing = readAxis(words);
    if (alongOneLine(as.up, as.facing)) {
        throw Problem{"the avatar cannot face along the axis that is up"};
    }
    as.moved = words.vec3();
    return as;
}

// Three of the first `count` particles or points.
std::array<uint32_t, 3> readTriangle(Words& words,
                                     std::size_t count,
                                     const char* otherwise) {
    std::array<uint32_t, 3> triangle{};
    for (uint32_t& corner : triangle) {
        const long long point = words.whole();
        if (point < 0 || std::cmp_greater_equal(point, count)) {
            throw Problem{otherwise};
        }
        corner = static_cast<uint32_t>(point);
    }
    return triangle;
}

// A drape as far as it has been read.
struct ReadingDrape {
    std::size_t panels = 0;                    // how many the drape's line announces
    std::size_t particles = 0, triangles = 0;  // how many the latest cloth line announces
    std::size_t line = 0;                      // the drape's line

    // Whether everything that was announced has come.
    bool whole(const SavedDrape& drape) const { return drape.panels.size() == panels && latestWhole(drape); }
    bool latestWhole(const SavedDrape& drape) const {
        if (drape.panels.empty()) {
            return true;
        }
        const DrapedPanel& latest = drape.panels.back();
        const auto allOrNone = [&](const auto& some) { return some.empty() || some.size() == particles; };
        return latest.at.size() == particles && latest.triangles.size() == triangles && allOrNone(latest.speed) &&
               allOrNone(latest.searchedAt) && allOrNone(latest.skinFoundAt);
    }
};

// Reads a file line by line: each kind of line has a function of its own, and
// what has been read grows into the document and the scene.
class Reader {
public:
    std::variant<SavedScene, FileError> read(std::string_view text) {
        while (!text.empty()) {
            const std::size_t end = text.find('\n');
            std::string_view line = text.substr(0, end);
            if (line.ends_with('\r')) {
                line.remove_suffix(1);  // git and editors on Windows may change the line ends
            }
            text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
            ++m_lineNumber;
            try {
                Words words(line);
                if (words.done()) {
                    continue;
                }
                const std::string what = words.word();
                if (m_version == 0) {
                    readFirstLine(what, words);
                    continue;
                }
                if (m_ended) {
                    throw Problem{"there is more after the end of the file"};
                }
                readLine(what, words);
                if (!words.done()) {
                    throw Problem{"there is more on the line than expected"};
                }
            } catch (const Problem& problem) {
                return FileError{m_lineNumber, problem.message};
            }
        }
        return finish();
    }

private:
    void readFirstLine(const std::string& what,
                       Words& words) {
        if (what != programWord) {
            throw Problem{"this is not a Twintailor file"};
        }
        const long long version = words.whole();
        if (version < 1 || version > formatVersion) {
            throw Problem{"this file was written by a newer version"};
        }
        m_version = version;
        if (m_version < 5) {
            m_doc.set(FabricId{}, asBefore(Fabric{}));
        }
    }

    // Before a fabric had a stretch and a damping of its own, none did.
    static Fabric asBefore(Fabric fabric) {
        fabric.stretchWarp = fabric.stretchWeft = fabric.stretchBias = fabric.damping = 0.0;
        return fabric;
    }

    // A line after the first, by the word it begins with.
    void readLine(const std::string& what,
                  Words& words) {
        using Read = void (Reader::*)(Words&);
        static constexpr auto kinds = std::to_array<std::pair<std::string_view, Read>>({
            {"next", &Reader::readNext},
            {"parameter", &Reader::readParameter},
            {"panel", &Reader::readPanel},
            {"arrange", &Reader::readArrangement},
            {"worn", &Reader::readWearOrder},
            {"panelfabric", &Reader::readPanelFabric},
            {"grain", &Reader::readGrain},
            {"op", &Reader::readOperation},
            {"seam", &Reader::readSeam},
            {"measure", &Reader::readMeasurement},
            {"ease", &Reader::readEase},
            {"fabric", &Reader::readFabric},
            {"frozen", &Reader::readInactive},
            {"still", &Reader::readFrozen},
            {"hidden", &Reader::readHidden},
            {"hiddenseam", &Reader::readHiddenSeam},
            {"hiddenmeasure", &Reader::readHiddenMeasurement},
            {"body", &Reader::readBody},
            {"ground", &Reader::readGround},
            {"drape", &Reader::readDrape},
            {"cloth", &Reader::readCloth},
            {"d", &Reader::readParticle},
            {"f", &Reader::readClothTriangle},
            {"s", &Reader::readSpeed},
            {"n", &Reader::readSearchedAt},
            {"r", &Reader::readStopped},
            {"k", &Reader::readSkinFoundAt},
            {"avatar", &Reader::readAvatar},
            {"import", &Reader::readAvatarImport},
            {"v", &Reader::readAvatarPoint},
            {"t", &Reader::readAvatarTriangle},
            {lastLine, &Reader::readEnd},
        });
        const auto* kind = findBy(kinds, what, &std::pair<std::string_view, Read>::first);
        if (!kind) {
            throw Problem{std::format("\"{}\" is not something this version knows", what)};
        }
        (this->*kind->second)(words);
    }

    // What can only be told once the last line has been read.
    std::variant<SavedScene, FileError> finish() {
        if (m_version == 0) {
            return FileError{0, "the file is empty"};
        }
        if (m_state.drape && !m_drape.whole(*m_state.drape)) {
            return FileError{m_drape.line, "the draped cloth is cut short: the file is incomplete"};
        }
        if (m_body.avatar) {
            if (m_body.avatar->surface.points.size() != m_body.points || m_body.avatar->surface.triangles.size() != m_body.triangles) {
                return FileError{m_body.line, "the avatar is cut short: the file is incomplete"};
            }
            m_doc.setAvatar(std::move(m_body.avatar));
        }
        if (m_version >= 2 && !m_ended) {
            return FileError{
                m_lineNumber,
                "the file is incomplete: its end is missing, as after a copy or a download that broke off. Open another copy of it"};
        }
        return SavedScene{std::move(m_doc), std::move(m_state)};
    }

    // An id that no line before this one has taken.
    uint32_t fresh(uint32_t id) {
        if (std::ranges::contains(m_seen, id)) {
            throw Problem{std::format("the id {} is used twice", id)};
        }
        m_seen.push_back(id);
        return id;
    }

    // A panel the scene's lines name: they come after the pattern's.
    PanelId knownPanel(Words& words) {
        const PanelId id{words.id()};
        if (!m_doc.contains(id)) {
            throw Problem{"this names a panel that is not in the file"};
        }
        return id;
    }

    // ---- The pattern ----

    void readNext(Words& words) {
        const uint32_t next = words.id();
        if (next > 1) {
            DocumentAccess::used(m_doc, next - 1);
        }
    }

    void readParameter(Words& words) {
        const Param id{fresh(words.id())};
        std::string name = words.word();
        Parameter parameter{std::move(name), readExpr(words)};
        if (!words.done()) {
            if (words.word() != "unit") {
                throw Problem{"a parameter has something after its value that is not its unit"};
            }
            const std::string unit = words.word();
            const std::optional<std::size_t> place = placeOf(unitNames, unit);
            if (!place) {
                throw Problem{std::format("\"{}\" is not a unit this version knows", unit)};
            }
            parameter.unit = static_cast<Unit>(*place);
        }
        DocumentAccess::restore(m_doc, id, std::move(parameter));
    }

    void readPanel(Words& words) {
        const PanelId id{fresh(words.id())};
        Panel description;
        description.name = words.word();
        description.construction = words.whole() != 0;
        description.at = words.vec2();
        description.angle = words.real();
        if (!words.done()) {
            description.particleDistance = words.particleDistance();  // none: the default
        }
        DocumentAccess::restore(m_doc, id, std::move(description));
        m_panel = id;
    }

    // The window writes no wear order outside its limits, so one that is has been damaged.
    void readWearOrder(Words& words) {
        if (!m_panel) {
            throw Problem{"a wear order comes before any panel"};
        }
        const long long order = words.whole();
        if (order < 0 || order > outermostWearOrder) {
            throw Problem{std::format("a panel's wear order must be from 0 to {}", outermostWearOrder)};
        }
        m_doc.setWearOrder(*m_panel, static_cast<int>(order));
    }

    void readArrangement(Words& words) {
        if (!m_panel) {
            throw Problem{"an arrangement comes before any panel"};
        }
        Arrangement in;
        in.placed = true;
        in.at = words.vec3();
        in.turn = words.real();
        in.tilt = words.real();
        in.roll = words.real();
        in.wrap = words.real();
        if (!words.done()) {
            in.anchor = words.vec2();  // none: the middle of the outline's box
        }
        m_doc.arrange(*m_panel, in);
    }

    void readOperation(Words& words) {
        if (!m_panel) {
            throw Problem{"an operation comes before any panel"};
        }
        const PanelId panel = *m_panel;
        const OpId id{fresh(words.id())};
        const std::string type = words.word();
        const std::optional<std::size_t> kind = placeOf(typeNames, type);
        if (!kind) {
            throw Problem{std::format("\"{}\" is not a kind of operation this version knows", type)};
        }
        OpData data = emptyOperation(*kind, std::make_index_sequence<std::variant_size_v<OpData>>{});
        const bool enabled = words.whole() != 0;
        const std::size_t formulas = words.count();
        // A crease saved without its opening opens by nothing.
        const bool creaseWithoutOpening = std::holds_alternative<Crease>(data) && formulas + 1 == fields(data).size();
        // A line saved without where its bulge is highest is an arc.
        const bool lineOfAnArc = std::holds_alternative<LineBetween>(data) && formulas + 1 == fields(data).size();
        // Pleats saved without how far down they are stitched were stitched down to the hip line.
        const bool pleatsWithoutStitching = std::holds_alternative<Pleats>(data) && formulas == 4;
        // Pleats saved without how their folds are pressed were folded flat and held, all the way.
        const bool pleatsPressedFlat = std::holds_alternative<Pleats>(data) && formulas == 5;
        // A point saved without an offset is on its edge.
        const bool pointWithoutOffset = std::holds_alternative<AddPoint>(data) && formulas + 2 == fields(data).size();
        // A dart saved without a height had its depth and its tail as distances from its widest place (from
        // the edge, on the edge); without how far in it is from its edge, it is on the edge.
        const bool dartWithoutHeight =
            std::holds_alternative<Dart>(data) && (formulas + 1 == fields(data).size() || formulas + 4 == fields(data).size());
        if (formulas != fields(data).size() && !creaseWithoutOpening && !lineOfAnArc && !pleatsWithoutStitching && !pleatsPressedFlat &&
            !pointWithoutOffset && !dartWithoutHeight) {
            throw Problem{std::format("a {} has a different number of values", type)};
        }
        if (dartWithoutHeight) {
            std::vector<Expr> saved(formulas);
            for (Expr& value : saved) {
                value = readExpr(words);
            }
            std::get<Dart>(data) = dartOfDepthAndTail(saved);
        } else {
            for (std::size_t i = 0; i < formulas; ++i) {
                *fieldAt(data, i) = readExpr(words);
            }
        }
        if (pleatsWithoutStitching) {
            std::get<Pleats>(data).stitchedDown = std::get<Pleats>(data).hipDown;
        }
        const std::size_t slots = words.count();
        if (slots != references(data).size()) {
            throw Problem{std::format("a {} has a different number of references", type)};
        }
        for (std::size_t i = 0; i < slots; ++i) {
            if (setReferenceAt(data, i, readReference(words)) != ReferenceChange::Done) {
                throw Problem{std::format("a reference of this {} is of the wrong kind", type)};
            }
        }
        std::vector<long long> more(words.count());
        for (long long& value : more) {
            value = words.whole();
        }
        if (!setExtras(data, more)) {
            throw Problem{std::format("a {} has a different number of settings, or one that is not allowed", type)};
        }
        std::string name = words.done() ? std::string{} : words.word();
        DocumentAccess::restore(m_doc, panel, id, std::move(data), enabled, std::move(name));
    }

    void readSeam(Words& words) {
        const SeamId id{fresh(words.id())};
        Seam seam;
        if (m_version < 3) {
            // One whole edge to another, and whether the start of one meets the start of the other.
            const PanelId panelA{words.id()};
            const EdgeRef edgeA = readEdge(words);
            const PanelId panelB{words.id()};
            const EdgeRef edgeB = readEdge(words);
            const bool startToStart = words.whole() != 0;
            seam.a = {SeamStretch::whole({panelA, edgeA})};
            seam.b = {SeamStretch::whole({panelB, edgeB}, startToStart)};
        } else {
            for (std::vector<SeamStretch>* side : {&seam.a, &seam.b}) {
                side->resize(words.count());
                for (SeamStretch& stretch : *side) {
                    stretch.panel = PanelId{words.id()};
                    stretch.from.edge = readEdge(words);
                    stretch.from.at = words.real();
                    stretch.to.edge = readEdge(words);
                    stretch.to.at = words.real();
                    stretch.forwards = words.whole() != 0;
                }
                if (side->empty()) {
                    throw Problem{"a side of a seam has nothing sewn"};
                }
            }
        }
        // After its sides: how far it folds the cloth, if it does, and that it is off, if it is.
        while (!words.done()) {
            const std::string word = words.word();
            if (word == "fold") {
                seam.fold = words.real();
                if (!(std::abs(seam.fold) <= 180.0)) {
                    throw Problem{"a seam folds the cloth further than right back"};
                }
            } else if (word == "opens") {
                seam.opens = words.real();
                if (!(std::abs(seam.opens) <= 180.0)) {
                    throw Problem{"a seam's fold opens further than a half turn"};
                }
            } else if (word == "hold") {
                seam.hold = words.real();
                // Said as what fits, so that a hold that is no number is refused too.
                if (const bool fits = seam.hold >= 0.0 && seam.hold <= 1.0; !fits) {
                    throw Problem{"a seam holds its fold more than firmly, or less than not at all"};
                }
            } else if (word == "off") {
                seam.on = false;
            } else {
                throw Problem{"a seam is followed by a word this program does not know"};
            }
        }
        for (const std::vector<SeamStretch>* side : {&seam.a, &seam.b}) {
            for (const SeamStretch& stretch : *side) {
                if (!m_doc.contains(stretch.panel)) {
                    throw Problem{"a seam names a panel that is not in the file"};
                }
            }
        }
        DocumentAccess::restore(m_doc, id, std::move(seam));
    }

    void readMeasurement(Words& words) {
        const MeasurementId id{fresh(words.id())};
        Measurement measured;
        measured.name = words.word();
        const std::string lie = words.word();
        const auto place = std::ranges::find(lieNames, lie);  // NOLINT(readability-qualified-auto): an iterator
        if (place == lieNames.end()) {
            throw Problem{std::format("\"{}\" is not a way of laying a tape this version knows", lie)};
        }
        measured.lie = static_cast<TapeLie>(place - lieNames.begin());
        measured.length = words.real();
        while (!words.done()) {
            SurfaceSpot spot;
            spot.triangle = static_cast<uint32_t>(words.count(mostOfAnAvatar));
            spot.u = words.real();
            spot.v = words.real();
            measured.spots.push_back(spot);
            if (measured.spots.size() > mostSpotsOfAMeasurement) {
                throw Problem{"a measurement goes through too many spots"};
            }
        }
        // A tape round is laid at one spot, one along the skin goes through two or more.
        if (measured.spots.size() > 1 && measured.lie != TapeLie::Along) {
            throw Problem{"a tape round has more than one spot"};
        }
        if (measured.spots.size() == 1 && measured.lie == TapeLie::Along) {
            throw Problem{"a tape along the skin needs two spots at least"};
        }
        DocumentAccess::restore(m_doc, id, std::move(measured));
    }

    // The room a measurement has: its number and whether it is a share, after the measurement itself.
    void readEase(Words& words) {
        const MeasurementId id{words.id()};
        if (!m_doc.contains(id)) {
            throw Problem{"an ease is given to a measurement that is not in the file"};
        }
        Measurement measured = m_doc.get(id);
        measured.ease = words.real();
        measured.easeInPercent = words.count(1) != 0;
        m_doc.set(id, std::move(measured));
    }

    void readFabric(Words& words) {
        // Before a pattern could have several, its one fabric was saved as its thickness alone.
        const std::optional<FabricId> id = m_version < 5 ? std::nullopt : std::optional(FabricId{words.chosen()});
        Fabric fabric = asBefore({});
        if (id) {
            if (id->value != 0) {
                fresh(id->value);
            }
            fabric.name = words.word();
        }
        fabric.thickness = words.real();
        // Before a fabric had a stiffness of its own it followed from the thickness.
        fabric.stiffnessWarp = fabric.stiffnessWeft = fabric.stiffnessWarp * std::pow(fabric.thickness / Fabric{}.thickness, 2);
        if (!id) {
            checkFabric(fabric);
            m_doc.set(FabricId{}, std::move(fabric));
            return;
        }
        fabric.front = readColour(words);
        while (!words.done()) {
            const std::string what = words.word();
            if (what == "back") {
                fabric.back = readColour(words);
            } else if (what == "physics") {
                fabric.weight = words.real(), fabric.stiffnessWarp = fabric.stiffnessWeft = words.real(), fabric.friction = words.real();
            } else if (what == "weft") {
                fabric.stiffnessWeft = words.real();
            } else if (what == "stretch") {
                fabric.stretchWarp = words.real(), fabric.stretchWeft = words.real(), fabric.stretchBias = words.real();
            } else if (what == "damping") {
                fabric.damping = words.real();
            } else {
                throw Problem{"a fabric is followed by a word this program does not know"};
            }
        }
        checkFabric(fabric);
        if (!std::exchange(m_fabricsRead, true)) {
            DocumentAccess::clearFabrics(m_doc);
        } else if (m_doc.contains(*id)) {
            throw Problem{std::format("the id {} is used twice", id->value)};
        }
        DocumentAccess::restore(m_doc, *id, std::move(fabric));
    }

    // The window writes no number outside its limits, so one that is has been damaged.
    static void checkFabric(const Fabric& fabric) {
        for (const FabricNumber& number : fabricNumbers) {
            if (!number.allows(fabric.*number.number)) {
                throw Problem{
                    std::format("the fabric's {} must be between {:g} and {:g} {}", number.name, number.least, number.most, number.unit)};
            }
        }
    }

    static FabricColour readColour(Words& words) {
        FabricColour colour;
        for (uint8_t* part : {&colour.red, &colour.green, &colour.blue}) {
            *part = static_cast<uint8_t>(words.count(255));
        }
        return colour;
    }

    void readPanelFabric(Words& words) {
        if (!m_panel) {
            throw Problem{"a fabric is chosen before any panel"};
        }
        const FabricId fabric{words.chosen()};
        if (!m_doc.contains(fabric)) {
            throw Problem{"a panel is cut from a fabric that is not in the file"};
        }
        m_doc.setFabric(*m_panel, fabric);
    }

    void readGrain(Words& words) {
        if (!m_panel) {
            throw Problem{"a grain comes before any panel"};
        }
        m_doc.setGrain(*m_panel, words.real());
    }

    // ---- How the scene was left ----

    void readInactive(Words& words) {
        m_state.inactive.push_back(knownPanel(words));
        std::erase(m_state.frozen, m_state.inactive.back());
    }
    void readFrozen(Words& words) {
        if (const PanelId panel = knownPanel(words); !std::ranges::contains(m_state.inactive, panel)) {
            m_state.frozen.push_back(panel);
        }
    }
    void readHidden(Words& words) { m_state.hidden.push_back(knownPanel(words)); }

    void readHiddenSeam(Words& words) {
        const SeamId id{words.id()};
        if (!m_doc.contains(id)) {
            throw Problem{"this names a seam that is not in the file"};
        }
        m_state.hiddenSeams.push_back(id);
    }

    void readHiddenMeasurement(Words& words) {
        const MeasurementId id{words.id()};
        if (!m_doc.contains(id)) {
            throw Problem{"this names a measurement that is not in the file"};
        }
        m_state.hiddenMeasurements.push_back(id);
    }

    void readBody(Words& words) {
        const std::string how = words.word();
        if (how == "hidden") {
            m_state.bodyHidden = true;
        } else if (how == "seethrough") {
            m_state.bodySeeThrough = true;
        } else {
            throw Problem{std::format("\"{}\" is not a way of showing the body this version knows", how)};
        }
    }

    void readGround(Words& words) {
        const std::string how = words.word();
        if (how != "on" && how != "off") {
            throw Problem{std::format("\"{}\" is not a way of having the ground this version knows", how)};
        }
        m_state.ground.on = how == "on";
        if (words.done()) {
            return;  // a file of 0.2 says no height
        }
        m_state.ground.height = words.real();
        if (m_state.ground.height < Ground::lowestHeight || m_state.ground.height > Ground::highestHeight) {
            throw Problem{std::format("the ground's height must be between {:g} and {:g} cm", Ground::lowestHeight, Ground::highestHeight)};
        }
    }

    void readDrape(Words& words) {
        if (m_state.drape) {
            throw Problem{"there is a second drape"};
        }
        m_state.drape.emplace();
        m_state.drape->time = words.real();
        m_state.drape->sewing = words.whole() != 0;
        m_drape.panels = words.count(mostOfAnAvatar);
        while (!words.done()) {
            const std::string what = words.word();
            if (what == "eager") {
                m_state.drape->eagerness = readEagerness(words);
                m_state.drape->pushedOut.between = m_state.drape->eagerness;  // "pushed" after it says otherwise
            } else if (what == "pushed") {
                PushedOut& pushed = m_state.drape->pushedOut;
                pushed.between = readEagerness(words);
                const auto times = [&] { return static_cast<std::uint32_t>(words.count(PushedOut::notYet)); };
                for (std::array<std::uint32_t, 2>* const each : {&pushed.fewest, &pushed.inVain}) {
                    for (std::uint32_t& one : *each) {
                        one = times();
                    }
                }
                pushed.leftSome = times();
            } else if (what == "searched") {
                m_state.drape->searchedWithin = words.real();
                if (m_state.drape->searchedWithin <= 0.0) {
                    throw Problem{"near cloth is searched for within more than 0 cm"};
                }
            } else if (what == "parts") {
                for (int& times : m_state.drape->lookedForParts) {
                    times = static_cast<int>(words.count());
                }
            } else {
                throw Problem{std::format("\"{}\" is nothing this version knows of a drape", what)};
            }
        }
        m_drape.line = m_lineNumber;
    }

    static double readEagerness(Words& words) {
        const double eagerness = words.real();
        if (eagerness < 0.0 || eagerness > 1.0) {
            throw Problem{"cloth is pushed out with 0 to 1 of the full strength"};
        }
        return eagerness;
    }

    static double readLeast(Words& words) {
        const double least = words.real();
        if (least < 0.0) {
            throw Problem{"a part of the cloth is no smaller than 0"};
        }
        return least;
    }

    void readCloth(Words& words) {
        if (!m_state.drape || m_state.drape->panels.size() == m_drape.panels) {
            throw Problem{"there is more cloth than the drape announces"};
        }
        if (!m_drape.latestWhole(*m_state.drape)) {
            throw Problem{"the cloth before this one is cut short"};
        }
        DrapedPanel cloth;
        cloth.panel = knownPanel(words);
        cloth.anchor = words.vec2();
        m_drape.particles = words.count(mostOfAnAvatar);
        m_drape.triangles = words.count(mostOfAnAvatar);
        while (!words.done()) {
            if (const std::string how = words.word(); how == "draped") {
                cloth.draped = true;
            } else if (how == "eager") {
                cloth.eagernessOfParts = readEagerness(words);
            } else if (how == "least") {
                cloth.leastOfParts = readLeast(words);
            } else if (how == "with") {
                cloth.goesWith = knownPanel(words);
            } else {
                throw Problem{std::format("\"{}\" is not a way of draping this version knows", how)};
            }
        }
        m_state.drape->panels.push_back(std::move(cloth));
    }

    void readParticle(Words& words) {
        if (!m_state.drape || m_state.drape->panels.empty() || m_state.drape->panels.back().at.size() == m_drape.particles) {
            throw Problem{"there is a particle more than the cloth announces"};
        }
        const Vec2 flat = words.vec2();
        const Vec3 at = words.vec3();
        m_state.drape->panels.back().flat.push_back(flat);
        m_state.drape->panels.back().at.push_back(at);
    }

    void readClothTriangle(Words& words) {
        if (!m_state.drape || m_state.drape->panels.empty() || m_state.drape->panels.back().triangles.size() == m_drape.triangles) {
            throw Problem{"there is a triangle more than the cloth announces"};
        }
        m_state.drape->panels.back().triangles.push_back(
            readTriangle(words, m_drape.particles, "a triangle of the cloth names a particle that is not there"));
    }

    void readSpeed(Words& words) {
        if (!m_state.drape || m_state.drape->panels.empty() || m_state.drape->panels.back().speed.size() == m_drape.particles) {
            throw Problem{"there is a speed more than the cloth has particles"};
        }
        m_state.drape->panels.back().speed.push_back(words.vec3());
    }

    void readSearchedAt(Words& words) {
        if (!m_state.drape || m_state.drape->panels.empty() || m_state.drape->panels.back().searchedAt.size() == m_drape.particles) {
            throw Problem{"near cloth was searched for round a particle more than the cloth has"};
        }
        SearchedFrom from{.at = words.vec3()};
        if (!words.done()) {
            from.further = words.real();
        }
        m_state.drape->panels.back().searchedAt.push_back(from);
    }

    void readSkinFoundAt(Words& words) {
        if (!m_state.drape || m_state.drape->panels.empty() || m_state.drape->panels.back().skinFoundAt.size() == m_drape.particles) {
            throw Problem{"the skin was looked for under a particle more than the cloth has"};
        }
        m_state.drape->panels.back().skinFoundAt.push_back(words.vec3());
    }

    void readStopped(Words& words) {
        if (!m_state.drape || m_state.drape->panels.empty()) {
            throw Problem{"a particle was stopped where no cloth is"};
        }
        const long long particle = words.whole();
        if (particle < 0 || std::cmp_greater_equal(particle, m_drape.particles)) {
            throw Problem{"a particle was stopped that the cloth does not have"};
        }
        m_state.drape->panels.back().stopped.push_back({.particle = static_cast<uint32_t>(particle), .asked = words.vec3()});
    }

    // ---- The avatar ----

    void readAvatar(Words& words) {
        if (m_body.avatar) {
            throw Problem{"there is a second avatar"};
        }
        m_body.avatar = std::make_shared<Avatar>();
        m_body.avatar->name = words.word();
        m_body.points = words.count(mostOfAnAvatar);
        m_body.triangles = words.count(mostOfAnAvatar);
        m_body.line = m_lineNumber;
    }

    void readAvatarImport(Words& words) {
        if (!m_body.avatar) {
            throw Problem{"an import comes before the avatar it is of"};
        }
        if (m_body.imported) {
            throw Problem{"there is a second import of the avatar"};
        }
        m_body.avatar->readAs = readImport(words);
        m_body.imported = true;
    }

    // These two fill the avatar through its pointer, so they could be const; they
    // are not, to stand in readLine's table with the rest.
    void readAvatarPoint(Words& words) {  // NOLINT(readability-make-member-function-const)
        if (!m_body.avatar || m_body.avatar->surface.points.size() == m_body.points) {
            throw Problem{"there is a point more than the avatar announces"};
        }
        m_body.avatar->surface.points.push_back(words.vec3());
    }

    void readAvatarTriangle(Words& words) {  // NOLINT(readability-make-member-function-const)
        if (!m_body.avatar || m_body.avatar->surface.triangles.size() == m_body.triangles) {
            throw Problem{"there is a triangle more than the avatar announces"};
        }
        m_body.avatar->surface.triangles.push_back(
            readTriangle(words, m_body.points, "a triangle of the avatar names a point that is not there"));
    }

    // The word is all of its line; that nothing follows it is checked as for every line.
    void readEnd(Words&) { m_ended = true; }

    Document m_doc;
    SceneState m_state;
    ReadingDrape m_drape;
    ReadingAvatar m_body;
    std::vector<uint32_t> m_seen;    // every id read so far
    std::optional<PanelId> m_panel;  // the panel the "op" lines belong to
    std::size_t m_lineNumber = 0;
    bool m_fabricsRead = false;  // a fabric of the file has taken the place of a new document's
    long long m_version = 0;     // as the first line says; 0 until it has been read
    bool m_ended = false;        // the last line has come
};

}  // namespace

std::variant<SavedScene, FileError> fromText(std::string_view text) { return Reader().read(text); }

//----------------------------------------------------------------------------
// Saving a file to disk and opening one. Writing asks the system, and not the
// standard library, which cannot wait for the disk.

namespace {

enum class Written : uint8_t { All, NotOpened, NotAll };

// Writes `text` as the whole of `file` and returns once the disk has it. Without
// that wait a power cut, after the file has taken another's place, may leave it
// empty or half.
#ifdef _WIN32

Written writeToDisk(const std::filesystem::path& file,
                    std::string_view text) {
    void* const opened = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (opened == INVALID_HANDLE_VALUE) {
        return Written::NotOpened;
    }
    bool all = true;
    while (all && !text.empty()) {
        const auto piece = static_cast<DWORD>(std::min<std::size_t>(text.size(), 1U << 30U));  // what one call can take
        DWORD taken = 0;
        all = WriteFile(opened, text.data(), piece, &taken, nullptr) != 0 && taken > 0;
        text.remove_prefix(taken);
    }
    all = all && FlushFileBuffers(opened) != 0;
    all = CloseHandle(opened) != 0 && all;
    return all ? Written::All : Written::NotAll;
}

// Puts the file `from` in the place of `to` in one step, which the disk has when it returns.
bool moveOver(const std::filesystem::path& from,
              const std::filesystem::path& to) {
    return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

#else

Written writeToDisk(const std::filesystem::path& file,
                    std::string_view text) {
    const int opened = ::creat(file.c_str(), 0666);
    if (opened < 0) {
        return Written::NotOpened;
    }
    bool all = true;
    while (all && !text.empty()) {
        const ssize_t taken = ::write(opened, text.data(), text.size());
        all = taken > 0;
        if (all) {
            text.remove_prefix(static_cast<std::size_t>(taken));
        }
    }
    all = all && ::fsync(opened) == 0;
    all = ::close(opened) == 0 && all;
    return all ? Written::All : Written::NotAll;
}

// Puts the file `from` in the place of `to` in one step, which the disk has when it returns.
bool moveOver(const std::filesystem::path& from,
              const std::filesystem::path& to) {
    std::error_code failed;
    std::filesystem::rename(from, to, failed);
    if (failed) {
        return false;
    }
    const std::filesystem::path folder = to.has_parent_path() ? to.parent_path() : std::filesystem::path(".");
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): the system has no other way to open a folder
    if (const int opened = ::open(folder.c_str(), O_RDONLY); opened >= 0) {
        ::fsync(opened);  // the folder holds the new name
        ::close(opened);
    }
    return true;
}

#endif

// As moveOver. On Windows that fails while another program holds `to`, which may
// be only for a moment, so it is tried again after growing waits, about half a
// second in all.
bool replaceFile(const std::filesystem::path& from,
                 const std::filesystem::path& to) {
    using std::chrono::milliseconds;
    bool moved = moveOver(from, to);
    for (milliseconds wait{1}; !moved && wait <= milliseconds{256}; wait *= 2) {
        std::this_thread::sleep_for(wait);
        moved = moveOver(from, to);
    }
    return moved;
}

}  // namespace

std::filesystem::path filePath(std::string_view utf8) { return {std::u8string(utf8.begin(), utf8.end())}; }

std::string writeFile(const std::string& path,
                      std::string_view text) {
    const std::filesystem::path target = filePath(path);
    std::filesystem::path beside = target;
    beside += ".saving";
    std::error_code ignored;
    const Written written = writeToDisk(beside, text);
    if (written == Written::NotOpened) {
        return std::format("could not open \"{}\" for writing", path);
    }
    if (written == Written::NotAll) {
        std::filesystem::remove(beside, ignored);
        return std::format("could not write \"{}\"", path);
    }
    if (!replaceFile(beside, target)) {
        std::filesystem::remove(beside, ignored);
        return std::format("could not replace \"{}\": it may be read-only or open in another program", path);
    }
    return {};
}

std::string save(const Document& doc,
                 const std::string& path,
                 const SceneState& state) {
    return writeFile(path, toText(doc, state));
}

std::variant<SavedScene, FileError> open(const std::string& path) {
    // All of it at once, into a string of its size: running out of memory is then
    // thrown, where a stream that grows would stop short without a word.
    std::ifstream file(filePath(path), std::ios::binary | std::ios::ate);
    const std::streamoff size = file ? static_cast<std::streamoff>(file.tellg()) : -1;
    if (size < 0) {
        return FileError{0, std::format("could not open \"{}\"", path)};
    }
    std::string text(static_cast<std::size_t>(size), '\0');
    file.seekg(0);
    if (!file.read(text.data(), size)) {
        return FileError{0, std::format("could not read \"{}\"", path)};
    }
    return fromText(text);
}

}  // namespace twintailor
