// Copyright (C) 2012-2019 The VPaint Developers.
// See the COPYRIGHT file at the top-level directory of this distribution
// and at https://github.com/dalboris/vpaint/blob/master/COPYRIGHT
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// ===========================================================================
// InbetweenFaceExt.cpp
//
// Additive extension of VPaint: it does not modify any file of VPaint. It is
// compiled into the application by Gui/VPaintExt.pro (which includes Gui.pro),
// and, when the main window is created, hooks itself on three existing actions
// of VPaint (same shortcuts, icons and buttons as in the original):
//
//   I        "Inbetween selection"
//   H        "Add holes"          (Scene::addCyclesToFace)
//   Ctrl+H   "Remove holes"       (Scene::removeCyclesFromFace)
//
// For each of them, the original slot is still called whenever the selection
// is not one this file knows what to do with, so that everything else behaves
// exactly as before (key vertices and key edges are still handled by the
// original code).
//
// What the I key does in addition:
//
//   1. Two key faces (Shift-select one in each of two frames), or several
//      pairs of them: creates the inbetween face. For each boundary cycle of
//      the first face, the inbetween vertices and edges which have already been
//      created are used, even if they have been keyframed at intermediate
//      frames (chains of inbetween cells with key cells between them), or if
//      they connect paths of several key edges. A cycle for which there is
//      nothing yet is interpolated by a closed inbetween edge, which is created
//      on the fly, towards the cycle of the second face it resembles the most
//      (no vertex needed). Faces with holes are supported.
//
//      The faces of a frame may be several, as a face which splits into pieces
//      or pieces which merge into a face: select all of them (Shift) in one frame
//      and the other face(s) in the other frame. The pieces touch along edges or at
//      vertices, and one inbetween face is created from the boundary of the whole.
//      Key vertices (points), key open edges (strokes) and key closed edges which
//      are selected with them in a frame go along: a stroke which touches the faces
//      is part of the boundary (gone along forth and back), the ones which do not
//      touch anything are cycles of their own. Everything which works for two
//      faces works for such groups, and through any number of intermediate
//      keyframes: rings of inbetween edges (also with antennas at their ends), rings
//      which are cut differently at the intermediate keyframes, boundaries which
//      change their nature on the way, and, when nothing exists, a closed
//      inbetween edge.
//
//   2. One key face in a frame and, in the other frame, one key vertex, or
//      some key edges (a single edge, open or closed, a path or a loop of
//      several edges, possibly with vertices on them): the face shrinks to the
//      target (or grows from it), or morphs to it if it is a closed curve.
//
//   3. Two key open edges (or two paths of several key open edges), one in each
//      frame: as in the original, an inbetween open edge is created, but the
//      direction in which the second edge is used is not guessed from the
//      tangents any more (this is what makes the inbetween edge flip, and what
//      "inverse direction" of the advanced settings works around): the key
//      vertices decide, as for faces. Shift-select, together with the two
//      edges, one end vertex in each frame: they correspond to each other (an
//      inbetween vertex is created if there is none yet). With no vertex selected,
//      the inbetween vertices which already connect the ends of the two edges
//      are used (also through key vertices of intermediate frames). If nothing
//      decides, the original code runs, as before.
//
// The H and Ctrl+H keys add holes to / remove holes from an inbetween face:
// select the inbetween face and, inside it, inbetween vertices (point holes),
// inbetween closed edges, inbetween open edges forming a loop, or another
// inbetween face; the hole is added as one more animated cycle. (If a key face
// is selected, the original code runs.)
//
//   - The boundary of a hole may go through intermediate keyframes (key vertices,
//     key edges between inbetween cells): the chains are found like those of a face.
//   - A hole may live a shorter time than its face. If it begins after the face
//     does, or ends before it, the face is cut by a keyframe there (the command
//     "Keyframe" of VPaint), and the hole is given to the piece of the face which
//     lives exactly as long as the hole. The new key face gets the boundary of the
//     hole as one of its cycles: the hole is there at its first and at its last
//     frame, then it is gone (it "pops", like an inbetween face towards key edges
//     with no face). A hole longer than its face is refused.
//
// The Paint tool: when the original paint bucket finds no face under the cursor (it
// gives up on busy drawings: walks which are not simple cycles, edges leaving a vertex
// in nearly the same direction, ...), the face is computed as a planar map: the frame's
// key edges are made into a graph, the dangling parts are pruned, the faces are the
// closed walks obtained by turning at each vertex, the face under the cursor is the
// smallest one which contains it, and the drawings inside it are its holes. VPaint then
// creates it exactly as if it had found it (preview and click). When VPaint finds a
// face by itself nothing is changed.
//
// The box "Depth" of the top tool bar shows, and sets, the depth of the selected
// faces (key faces and inbetween faces; select several with Shift or Ctrl). Type
// a number (positive, negative or decimal) and press Enter: the larger the
// number, the closer to the front, and a face hides the faces behind it. Faces
// with the same number keep the order they have. The stacking is what VPaint
// draws and saves; the numbers are kept for the session (see DepthStore).
//
// The first part of this file does not depend on Qt nor on VPaint: it only
// works on integers (cell ids), so that it can be tested on its own.
// ===========================================================================

#include <vector>
#include <map>
#include <deque>
#include <set>
#include <queue>
#include <functional>
#include <string>
#include <algorithm>
#include <utility>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <memory>

#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QMap>
#include <QMessageBox>
#include <QMouseEvent>
#include <QObject>
#include <QPointer>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QToolBar>
#include <QWidget>

#include "MainWindow.h"
#include "Scene.h"
#include "Layer.h"
#include "Global.h"
#include "View.h"

#include "VectorAnimationComplex/VAC.h"
#include "VectorAnimationComplex/EdgeGeometry.h"
#include "VectorAnimationComplex/Cell.h"
#include "VectorAnimationComplex/KeyVertex.h"
#include "VectorAnimationComplex/KeyEdge.h"
#include "VectorAnimationComplex/KeyFace.h"
#include "VectorAnimationComplex/KeyHalfedge.h"
#include "VectorAnimationComplex/InbetweenVertex.h"
#include "VectorAnimationComplex/InbetweenEdge.h"
#include "VectorAnimationComplex/InbetweenFace.h"
#include "VectorAnimationComplex/Cycle.h"
#include "VectorAnimationComplex/Path.h"
#include "VectorAnimationComplex/ProperCycle.h"
#include "VectorAnimationComplex/ProperPath.h"
#include "VectorAnimationComplex/AnimatedCycle.h"
#include "VectorAnimationComplex/AnimatedVertex.h"
#include "VectorAnimationComplex/EdgeSample.h"

// ===========================================================================
//   Part 1: matching of cycles through existing inbetween cells,
//           loops of inbetween edges, alignment of cycles (no Qt, no VAC)
// ===========================================================================

// PURE_BEGIN
// ---------------------------------------------------------------------------
// Layered rings (no Qt, no VAC either, so that it can be tested on its own)
//
// The animated cycles of the inbetween faces made from existing inbetween
// edges. This part works on integers (ids of cells and ranks of frames). It has
//
//   - the plain data on which the rest of this file finds how the cycles of two
//     key faces are connected (Half, Cyc, OpenEdge, VertexLink, Input, CyclePlan);
//   - the search of "layered rings" (findLayeredPlan(), LayerSearch): when the
//     inbetween edges between two key faces have been keyframed at intermediate
//     frames, and the key edges of such a keyframe are not cut in the same way
//     before and after it (an edge split in three, three edges merged, a vertex
//     born in the middle, ...), the boundary of the inbetween face is a ring of
//     inbetween edges for each layer between two frames;
//   - the nodes of the animated cycle which goes with such a plan
//     (buildLayerGrid()), with the pointers set as VPaint does when it keyframes
//     an inbetween edge, and their check (validateLayerGrid()), so that a grid
//     which would break VPaint (null pointers, a ring which does not close, a
//     track of vertices which is not followed) is never created;
//   - the "staged cycles" (findStagedPlan(), buildStagedGrid()): when the boundary
//     of the face changes its nature on the way (a ring of inbetween edges which
//     shrinks into a point, a point which grows into a ring, a ring which becomes
//     a closed curve...), it is a sequence of stages (ring / closed edge / vertex)
//     which meet at frames where the boundary is made of key cells only. It is
//     still a single inbetween face.
//
// createLayeredNodes() and createStagedNodes() turn the grids into AnimatedCycleNode objects.
// ---------------------------------------------------------------------------

namespace VectorAnimationComplex
{
namespace IFExt
{

struct Half
{
    int edge;
    bool side;
    Half() : edge(-1), side(true) {}
    Half(int e, bool s) : edge(e), side(s) {}
};

inline bool operator==(const Half & a, const Half & b)
{
    return a.edge == b.edge && a.side == b.side;
}

inline Half flipped(const Half & h)
{
    return Half(h.edge, !h.side);
}

// Same three kinds as VectorAnimationComplex::Cycle
enum CycleKind
{
    VertexCycle,      // a single key vertex
    ClosedEdgeCycle,  // a single closed key edge
    EdgeListCycle     // a circular list of open key edges
};

struct Cyc
{
    CycleKind kind;
    int vertex;                       // VertexCycle: id of the key vertex
    std::vector<Half> halves;         // ClosedEdgeCycle: 1 element. EdgeListCycle: N elements.
    std::vector<int> startVertices;   // EdgeListCycle: startVertices[i] = id of the key vertex
                                      // where halves[i] starts (when traversed in direction 'side')

    Cyc() : kind(EdgeListCycle), vertex(-1) {}
};

// An animated vertex, as the ids of its inbetween vertices (in time order).
typedef std::vector<int> VertexChain;

// Open inbetween edge
struct OpenEdge
{
    int id;
    std::vector<Half> before;   // empty if the before-path is a single key vertex
    std::vector<Half> after;    // empty if the after-path is a single key vertex
    int beforeVertex;           // id of the key vertex if before is empty, otherwise -1
    int afterVertex;            // id of the key vertex if after is empty, otherwise -1
    VertexChain start;          // start animated vertex
    VertexChain end;            // end animated vertex
    int nearRank;               // frame of 'before', as a rank: 0 = frame of the face, then increasing
    int farRank;                // frame of 'after' (same ranks)

    OpenEdge() : id(-1), beforeVertex(-1), afterVertex(-1), nearRank(0), farRank(1) {}
};

// Closed inbetween edge
struct ClosedEdge
{
    int id;
    Cyc before;
    Cyc after;
    int nearRank;
    int farRank;

    ClosedEdge() : id(-1), nearRank(0), farRank(1) {}
};

// Inbetween vertex linking two key vertices (only used for Steiner cycles)
struct VertexLink
{
    int id;
    int beforeVertex;
    int afterVertex;
    int nearRank;
    int farRank;

    VertexLink() : id(-1), beforeVertex(-1), afterVertex(-1), nearRank(0), farRank(1) {}
};

struct Input
{
    std::vector<Cyc> cycles1;               // cycles of the key face at t1
    std::vector<Cyc> cycles2;               // cycles of the key face at t2
    std::vector<OpenEdge> openEdges;        // all inbetween open edges from t1 to t2
    std::vector<ClosedEdge> closedEdges;    // all inbetween closed edges from t1 to t2
    std::vector<VertexLink> vertexLinks;    // all inbetween vertices from t1 to t2

    // For the layered rings (see LayerSearch): the inbetween open edges as they are, i.e., NOT chained through
    // the intermediate keyframes, the inbetween vertices of their animated vertices, and the rank of the
    // frame of the second face. The ranks of these are the frames at which something happens: keyframes of
    // the edges, and frames at which an animated vertex goes through a key vertex. Empty if not available.
    std::vector<OpenEdge> rawEdges;
    std::vector<VertexLink> rawVertices;
    int lastRank;

    // For the staged cycles (see findStagedPlan()): the inbetween closed edges as they are (not chained), with
    // the same ranks as rawEdges, and the vertices at the ends of the key edges (id of the key edge -> its start
    // vertex and its end vertex, -1 for the two if it is closed), to know the vertices of a key cycle.
    std::vector<ClosedEdge> rawClosed;
    std::map<int, std::pair<int,int> > keyEdgeEnds;

    Input() : lastRank(0) {}
};

// One edge of the ring: an inbetween open edge, traversed start->end (side == true)
// or end->start (side == false).
struct Step
{
    int edge;     // index in Input::openEdges
    bool side;
    Step(int e, bool s) : edge(e), side(s) {}
};

// One stage of a staged cycle (see findStagedPlan()): the boundary of the inbetween face is, between two frames, a
// ring of inbetween open edges, or a single inbetween closed edge, or a single inbetween vertex. The key cycle at
// the frame between two stages is made of key cells only.
struct Stage
{
    enum Kind
    {
        RingStage,      // layers of rings of inbetween open edges (as in a LayeredRing)
        ClosedStage,    // an inbetween closed edge: rawClosed[cell]
        VertexStage     // an inbetween vertex (the face is reduced to a point): rawVertices[cell]
    };

    Kind kind;
    int rankFrom;     // frames of the stage (ranks of the whole Input)
    int rankTo;
    Cyc from;         // the key cycles at its ends, as the animated cycle goes along them
    Cyc to;
    int cell;         // ClosedStage, VertexStage: index in rawClosed, rawVertices
    bool side;        // ClosedStage: traversed along the direction of its cycles
    std::vector< std::vector<Step> > layers;   // RingStage: the rings, the edges indexing the Input of the stage
    std::vector<int> shifts;                   // RingStage: see LayerSearch
    std::vector<int> edgeMap;                  // RingStage: index in the Input of the stage -> index in rawEdges

    Stage() : kind(RingStage), rankFrom(0), rankTo(0), cell(-1), side(true) {}
};

struct CyclePlan
{
    enum Kind
    {
        OpenRing,         // ring of inbetween open edges (and the inbetween vertices between them)
        ClosedEdgeNode,   // a single inbetween closed edge
        SteinerVertex,    // a single inbetween vertex
        LayeredRing,      // a ring of inbetween open edges for each layer between two frames (see LayerSearch)
        StagedCycle       // a sequence of stages of different kinds (see findStagedPlan())
    };

    Kind kind;
    std::vector<Step> steps;   // OpenRing: in traversal order. Consecutive steps share their animated vertex.
    int index;                 // ClosedEdgeNode: index in Input::closedEdges. SteinerVertex: index in Input::vertexLinks.
    bool side;                 // ClosedEdgeNode: orientation of the node
    int cycle2;                // index in Input::cycles2 of the matched cycle
    std::vector< std::vector<Step> > layers;   // LayeredRing: the ring of each layer (steps index Input::rawEdges)
    std::vector<int> shifts;   // LayeredRing: how many key edges before the first one of the previous key cycle
                               // the first edge of the ring of each layer starts (see LayerSearch)
    std::vector<Stage> stages; // StagedCycle

    CyclePlan() : kind(OpenRing), index(-1), side(true), cycle2(-1) {}
};

// ------------------------------- Implementation ----------------------------

namespace detail
{

inline std::vector<Half> reversedHalves(const std::vector<Half> & v)
{
    std::vector<Half> r;
    r.reserve(v.size());
    for(std::size_t i = v.size(); i > 0; --i)
        r.push_back(flipped(v[i-1]));
    return r;
}

} // namespace detail

namespace detail
{

// ------------------------------ Layered rings -------------------------------
//
// The inbetween edges which go from a face to the other frame may have been keyframed at intermediate
// times, and the key edges of such a keyframe are not necessarily cut in the same way before and after
// it: e.g., one inbetween edge coming from the first frame ends on three key edges, each of which has
// its own inbetween edge going on to the last frame. The chains of RingSearch cannot follow that.
//
// The frames at which something happens (the ranks) cut the time into layers: layer i goes from the
// rank i to the rank i+1. In each layer, the boundary of the inbetween face is a ring of inbetween
// open edges (and of the inbetween vertices between them). At the frame between two layers, the key
// cycle is made of "units": the key edges which end the edges that stop there (the "dying" edges),
// and the edges which go on living through the frame (the "long" ones), in the order of the ring. Each
// key edge is the start of exactly one edge of the next ring, which covers one or more consecutive
// key edges, and the long edges are in the next ring as they are:
//
//     layer 0:    A ------ B ------ C ------------ D        (inbetween edges)
//     frame 1:       a1 a2   b1      long edge D    c1       (units)
//     layer 1:    E  --  F --------- G                      (E covers a1; F covers a2 b1; G covers c1)
//
// The first and the last frame are those of the key faces: the ring of the first layer goes all around
// the cycle c1, the key edges at the end of the last ring make the cycle c2. An edge which grows
// from a key vertex (it covers no key edge) or ends on a key vertex (it leaves no key edge) may be at
// any frame: at the first (resp. last) frame, the vertex is the one of c1 (resp. c2); at a frame in the
// middle, it is the key vertex between the key units around it (an edge of a ring which collapses to a
// point there, while the other edges go on, or an edge which grows from a point there):
//
//     layer 0:    A ------ B ------ C ------ D        (C ends on a key vertex)
//     frame 1:      a1       b1     (none)     d1      (units: C has none)
//     layer 1:    E ------ F ------- G                 (E covers a1; F covers b1; G covers d1)
//
// Both vertices of such an edge, in the layer where it lives, are inbetween vertices which end (resp. start)
// at that key vertex.
//
// A ring is listed starting with the edge which covers the first unit (the first key edge of c1 for
// the first layer, the first unit of the previous ring otherwise); this edge may start before that
// unit, which is what the "shift" tells: the number of units which precede the first unit in it. This
// way, every ring has a single listing, and the search does not go through the same ring several times.

// One unit of the key cycle at a frame
struct LayerUnit
{
    bool isLong;     // an inbetween edge which lives on through the frame
    Half half;       // otherwise, the key halfedge, in the direction in which the ring goes along it
    int edge;        // isLong: index in Input::rawEdges
    bool side;       // isLong: direction in which the ring goes along it

    LayerUnit() : isLong(false), edge(-1), side(true) {}
};

inline LayerUnit keyUnit(const Half & h)
{
    LayerUnit u;
    u.half = h;
    return u;
}

inline LayerUnit longUnit(int edge, bool side)
{
    LayerUnit u;
    u.isLong = true;
    u.edge = edge;
    u.side = side;
    return u;
}

// The key halfedges at the end of an inbetween edge, in the order in which the ring goes along it
inline std::vector<Half> orientedAfter(const OpenEdge & e, bool side)
{
    return side ? e.after : reversedHalves(e.after);
}

// The key halfedges at the beginning of an inbetween edge, in the order in which the ring goes along it
inline std::vector<Half> orientedBefore(const OpenEdge & e, bool side)
{
    return side ? e.before : reversedHalves(e.before);
}

// The inbetween vertex which is, in layer `layer`, at the start (or at the end) of the edge e traversed
// in the direction `side`: the one of its animated vertex which lives during the layer. -1 if none.
inline int layerCellAt(const Input & in, const std::map<int,int> & cellIndex,
                       const OpenEdge & e, bool side, bool atStart, int layer)
{
    const VertexChain & chain = (atStart == side) ? e.start : e.end;
    for(std::size_t q = 0; q < chain.size(); ++q)
    {
        const std::map<int,int>::const_iterator it = cellIndex.find(chain[q]);
        if(it == cellIndex.end())
            continue;
        const VertexLink & v = in.rawVertices[it->second];
        if(v.nearRank <= layer && layer < v.farRank)
            return v.id;
    }
    return -1;
}

class LayerSearch
{
public:
    LayerSearch(const Input & in, const Cyc & c1, const Cyc & c2) :
        in_(in), c1_(c1), c2_(c2), last_(in.lastRank), rot_(0), maxBefore_(0), budget_(kBudget)
    {
        for(std::size_t k = 0; k < in.rawVertices.size(); ++k)
            cellIndex_[in.rawVertices[k].id] = static_cast<int>(k);
        for(std::size_t k = 0; k < in.rawEdges.size(); ++k)
            maxBefore_ = std::max(maxBefore_, static_cast<int>(in.rawEdges[k].before.size()));
    }

    // layers[i]: the ring of layer i. shifts[i]: see above (0 for the first layer: the first edge of the ring
    // covers the first halfedge of c1 as its (shifts[0]+1)-th one).
    bool run(std::vector< std::vector<Step> > & layers, std::vector<int> & shifts)
    {
        if(last_ < 1 || in_.rawEdges.empty() || c1_.kind == ClosedEdgeCycle)
            return false;
        std::vector<LayerUnit> units;
        if(c1_.kind == EdgeListCycle)
        {
            if(c1_.halves.empty() || c1_.startVertices.size() != c1_.halves.size())
                return false;
            for(std::size_t k = 0; k < c1_.halves.size(); ++k)
                units.push_back(keyUnit(c1_.halves[k]));
        }
        layers_.assign(static_cast<std::size_t>(last_), std::vector<Step>());
        shifts_.assign(static_cast<std::size_t>(last_), 0);
        if(!layer(0, units))
            return false;
        layers = layers_;
        shifts = shifts_;
        return true;
    }

private:
    enum { kBudget = 300000 };

    const Input & in_;
    const Cyc & c1_;
    const Cyc & c2_;
    const int last_;
    int rot_;          // first layer: circular shift of c1 (the ring is listed from c1.halves[rot_])
    int maxBefore_;
    int budget_;
    std::map<int,int> cellIndex_;
    std::vector< std::vector<Step> > layers_;
    std::vector<int> shifts_;

    int cellAt(const OpenEdge & e, bool side, bool atStart, int layer) const
    {
        return layerCellAt(in_, cellIndex_, e, side, atStart, layer);
    }

    // Key vertex of c1 at the junction located before the unit number `pos` of the first layer
    int junctionVertex(int pos) const
    {
        if(c1_.kind == VertexCycle)
            return c1_.vertex;
        const int n = static_cast<int>(c1_.halves.size());
        return c1_.startVertices[static_cast<std::size_t>(((pos % n) + rot_) % n)];
    }

    // The start (or the end) vertex of the key halfedge h, in the direction in which it is traversed. -1 if the
    // data does not tell (Input::keyEdgeEnds), or if the key edge is closed
    int halfVertex(const Half & h, bool start) const
    {
        const std::map<int, std::pair<int,int> >::const_iterator it = in_.keyEdgeEnds.find(h.edge);
        if(it == in_.keyEdgeEnds.end())
            return -1;
        return (h.side == start) ? it->second.first : it->second.second;
    }

    // Key vertex at the junction located before the unit number `pos` (the units are read cyclically) of
    // `seq`, the units of the key cycle at the first frame of layer i. -1 if it is not known: it is between two
    // edges which live on through the frame (then it is a key vertex only if the animated vertex goes through
    // one), or the data does not tell the ends of the key edges.
    int junctionVertexAt(int i, const std::vector<LayerUnit> & seq, int pos) const
    {
        if(i == 0)
            return junctionVertex(pos);
        const int n = static_cast<int>(seq.size());
        if(n == 0)
            return -1;
        const std::size_t p = static_cast<std::size_t>(pos % n);
        const LayerUnit & before = seq[(p + static_cast<std::size_t>(n) - 1) % static_cast<std::size_t>(n)];
        const LayerUnit & after = seq[p];
        if(!before.isLong)
            return halfVertex(before.half, false);
        if(!after.isLong)
            return halfVertex(after.half, true);
        return -1;
    }

    // Find the ring of layer i, given the units of the key cycle at its first frame (the halfedges of
    // c1 for the first layer), and, recursively, those of the next layers
    bool layer(int i, const std::vector<LayerUnit> & units)
    {
        const int n = static_cast<int>(units.size());
        std::vector<Step> steps;
        if(n == 0)
        {
            // c1 is a single vertex: a ring of edges growing from it
            if(i != 0)
                return false;
            rot_ = 0;
            shifts_[0] = 0;
            return ring(i, units, 0, 0, -1, -1, steps, std::vector<int>());
        }
        const int jmax = std::max(1, maxBefore_);
        for(int j = 0; j < n && j < jmax; ++j)
        {
            // the first edge of the ring starts j units before the first unit
            const int shift = (n - j) % n;
            std::vector<LayerUnit> seq(units.size());
            for(int k = 0; k < n; ++k)
                seq[static_cast<std::size_t>(k)] = units[static_cast<std::size_t>((k + shift) % n)];
            rot_ = shift;
            shifts_[static_cast<std::size_t>(i)] = j;
            steps.clear();
            if(ring(i, seq, j + 1, 0, -1, -1, steps, std::vector<int>()))
                return true;
            if(budget_ < 0)
                return false;
        }
        return false;
    }

    // Depth-first search of the ring of layer i around the units `seq`. pos: number of units covered so far.
    // cur, first: the inbetween vertex at the end of the last edge / at the start of the first one (-1: none yet).
    // minFirst: the number of units the first edge must cover at least.
    bool ring(int i, const std::vector<LayerUnit> & seq, int minFirst, int pos, int cur, int first,
              std::vector<Step> & steps, const std::vector<int> & zeroUsed)
    {
        if(--budget_ < 0)
            return false;
        const int n = static_cast<int>(seq.size());

        if(pos == n && !steps.empty() && cur == first && canonical(steps, n))
        {
            if(accept(i, steps))
                return true;
            if(budget_ < 0)
                return false;
        }

        if(pos < n && seq[static_cast<std::size_t>(pos)].isLong)
        {
            // The ring goes on with the edge which lives through the frame ...
            if(steps.empty() && minFirst > 1)
                return false;
            const LayerUnit & u = seq[static_cast<std::size_t>(pos)];
            const OpenEdge & e = in_.rawEdges[static_cast<std::size_t>(u.edge)];
            const int s = cellAt(e, u.side, true, i);
            const int t = cellAt(e, u.side, false, i);
            if(s >= 0 && t >= 0 && (steps.empty() || s == cur))
            {
                steps.push_back(Step(u.edge, u.side));
                const bool ok = ring(i, seq, minFirst, pos + 1, t, steps.size() == 1 ? s : first, steps, std::vector<int>());
                steps.pop_back();
                if(ok)
                    return true;
                if(budget_ < 0)
                    return false;
            }
            // ... or with the edges which grow from the key vertex before it (below: no other edge may
            // cover the unit, and the first edge of the ring is not one of those)
            if(steps.empty())
                return false;
        }

        for(std::size_t k = 0; k < in_.rawEdges.size(); ++k)
        {
            const OpenEdge & e = in_.rawEdges[k];
            if(e.nearRank != i || e.farRank <= i || e.farRank > last_)
                continue;
            const int len = static_cast<int>(e.before.size());

            for(int sd = 0; sd < 2; ++sd)
            {
                const bool side = (sd == 0);
                const int s = cellAt(e, side, true, i);
                const int t = cellAt(e, side, false, i);
                if(s < 0 || t < 0 || (!steps.empty() && s != cur))
                    continue;

                if(len == 0)
                {
                    // An edge which grows from a key vertex: the one of c1 at the first frame, otherwise the key
                    // vertex between the units around it (if the data tells it)
                    if(steps.empty() && n > 0)
                        continue;   // the first edge covers the first unit
                    const int jv = junctionVertexAt(i, seq, pos);
                    if(e.beforeVertex < 0 || (i == 0 ? e.beforeVertex != jv : (jv >= 0 && e.beforeVertex != jv)))
                        continue;
                    const int key = static_cast<int>(k) * 2 + sd;
                    if(std::find(zeroUsed.begin(), zeroUsed.end(), key) != zeroUsed.end())
                        continue;
                    std::vector<int> used = zeroUsed;
                    used.push_back(key);
                    steps.push_back(Step(static_cast<int>(k), side));
                    const bool ok = ring(i, seq, minFirst, pos, t, steps.size() == 1 ? s : first, steps, used);
                    steps.pop_back();
                    if(ok)
                        return true;
                }
                else
                {
                    if(steps.empty() && len < minFirst)
                        continue;
                    if(pos + len > n)
                        continue;
                    const std::vector<Half> bp = orientedBefore(e, side);
                    bool matches = true;
                    for(int q = 0; q < len && matches; ++q)
                    {
                        const LayerUnit & u = seq[static_cast<std::size_t>(pos + q)];
                        if(u.isLong || !(u.half == bp[static_cast<std::size_t>(q)]))
                            matches = false;
                    }
                    if(!matches)
                        continue;
                    steps.push_back(Step(static_cast<int>(k), side));
                    const bool ok = ring(i, seq, minFirst, pos + len, t, steps.size() == 1 ? s : first, steps, std::vector<int>());
                    steps.pop_back();
                    if(ok)
                        return true;
                }
                if(budget_ < 0)
                    return false;
            }
        }
        return false;
    }

    // A ring of edges all growing from the single vertex of c1 has no first unit to be listed from: it
    // is listed starting with its smallest edge
    bool canonical(const std::vector<Step> & steps, int n) const
    {
        if(n > 0)
            return true;
        for(std::size_t k = 1; k < steps.size(); ++k)
        {
            if(steps[k].edge < steps[0].edge ||
               (steps[k].edge == steps[0].edge && static_cast<int>(steps[k].side) < static_cast<int>(steps[0].side)))
                return false;
        }
        return true;
    }

    // A ring of layer i has been found: go on with the next layer, or check the end if this is the last
    bool accept(int i, const std::vector<Step> & steps)
    {
        if(i == last_ - 1)
        {
            for(std::size_t k = 0; k < steps.size(); ++k)
            {
                if(in_.rawEdges[static_cast<std::size_t>(steps[k].edge)].farRank != last_)
                    return false;
            }
            if(!endMatches(steps))
                return false;
            layers_[static_cast<std::size_t>(i)] = steps;
            return true;
        }

        std::vector<LayerUnit> next;
        for(std::size_t k = 0; k < steps.size(); ++k)
        {
            const OpenEdge & e = in_.rawEdges[static_cast<std::size_t>(steps[k].edge)];
            if(e.farRank == i + 1)
            {
                const std::vector<Half> after = orientedAfter(e, steps[k].side);
                for(std::size_t q = 0; q < after.size(); ++q)
                    next.push_back(keyUnit(after[q]));
            }
            else
            {
                next.push_back(longUnit(steps[k].edge, steps[k].side));
            }
        }
        if(next.empty())
            return false;
        layers_[static_cast<std::size_t>(i)] = steps;
        const int savedRot = rot_;
        const bool ok = layer(i + 1, next);
        rot_ = savedRot;
        return ok;
    }

    // Is the boundary at the last frame of the last ring the cycle c2? (up to the starting point and the direction)
    bool endMatches(const std::vector<Step> & steps) const
    {
        std::vector<Half> s2;
        std::vector<std::size_t> zeroPos;   // edges ending on a key vertex: position in s2 ...
        std::vector<int> zeroVertex;        // ... and the vertex
        for(std::size_t k = 0; k < steps.size(); ++k)
        {
            const OpenEdge & e = in_.rawEdges[static_cast<std::size_t>(steps[k].edge)];
            if(e.after.empty())
            {
                zeroPos.push_back(s2.size());
                zeroVertex.push_back(e.afterVertex);
            }
            else
            {
                const std::vector<Half> a = orientedAfter(e, steps[k].side);
                s2.insert(s2.end(), a.begin(), a.end());
            }
        }

        if(c2_.kind == VertexCycle)
        {
            if(!s2.empty())
                return false;
            for(std::size_t k = 0; k < zeroVertex.size(); ++k)
            {
                if(zeroVertex[k] != c2_.vertex)
                    return false;
            }
            return true;
        }
        if(c2_.kind != EdgeListCycle)
            return false;
        const std::size_t n = c2_.halves.size();
        if(s2.size() != n || n == 0 || c2_.startVertices.size() != n)
            return false;

        for(int dir = 0; dir < 2; ++dir)
        {
            std::vector<Half> halves;
            std::vector<int> starts(n);
            if(dir == 0)
            {
                halves = c2_.halves;
                starts = c2_.startVertices;
            }
            else
            {
                halves = reversedHalves(c2_.halves);
                for(std::size_t k = 0; k < n; ++k)
                    starts[k] = c2_.startVertices[(n - k) % n];
            }
            for(std::size_t r = 0; r < n; ++r)
            {
                bool same = true;
                for(std::size_t q = 0; q < n && same; ++q)
                {
                    if(!(halves[(q + r) % n] == s2[q]))
                        same = false;
                }
                if(!same)
                    continue;
                bool zerosOk = true;
                for(std::size_t k = 0; k < zeroPos.size(); ++k)
                {
                    if(starts[(zeroPos[k] + r) % n] != zeroVertex[k])
                        zerosOk = false;
                }
                if(zerosOk)
                    return true;
            }
        }
        return false;
    }
};

} // namespace detail

// Find the layered ring which connects the cycle c1 of face 1 to the cycle c2 of face 2 (kind LayeredRing)
// through the inbetween open edges Input::rawEdges, which may have been keyframed at intermediate frames.
inline bool findLayeredPlan(const Input & in, const Cyc & c1, const Cyc & c2, CyclePlan & plan)
{
    if(c1.kind == ClosedEdgeCycle || in.lastRank < 1 || in.rawEdges.empty())
        return false;
    detail::LayerSearch search(in, c1, c2);
    std::vector< std::vector<Step> > layers;
    std::vector<int> shifts;
    if(!search.run(layers, shifts))
        return false;
    plan.kind = CyclePlan::LayeredRing;
    plan.layers = layers;
    plan.shifts = shifts;
    plan.steps.clear();
    plan.index = -1;
    plan.side = true;
    return true;
}

// ------------------------- Nodes of a layered ring --------------------------
//
// The nodes of the animated cycle which goes with a LayeredRing, as plain data. An animated cycle is a
// grid of nodes (cf. AnimatedCycle.h). A node has a cell, and 4 pointers: around the cycle at a given time
// (previous/next), and in time (before/after). The pointers are set as VPaint does it when it keyframes an
// inbetween edge or splits a key edge (AnimatedCycle::replaceInbetweenEdge(), replaceEdges()), since these
// functions are used on the cycles afterwards:
//
//   - the nodes of a ring alternate between edges and vertices. A vertex node lives as long as the one
//     of its two neighbours which lives the shortest time: the vertex "tracks" cross the frames at which the
//     edges around them change, going through key vertices (inbetween vertex - key vertex - inbetween vertex);
//   - an inbetween edge node has, as next, the FIRST node of the track of its end vertex which lives at some
//     time of the edge, and, as previous, the LAST node of the track of its start vertex which does
//     (AnimatedCycleNode::next(time) and previous(time) go on from there, with after() and before());
//   - a key edge node has, as previous and next, the key vertex nodes at its ends;
//   - a vertex node has, as previous and next, the edge nodes around it (key edge nodes if it is a key vertex),
//     which live during its whole life;
//   - in time, an edge node which dies at a frame has as after the first one of the key edge nodes there
//     (key edges at the end of the edge), and an edge node which starts there has as before the last
//     one of those which it covers. All the key edge nodes (and the key vertex nodes between them,
//     if the end is a path of several key edges) which belong to the end of a dying edge have it as
//     before, and as after the edge which covers them in the next layer. A key vertex node
//     has as before either the dying edge which has it in the interior of its end path, or the vertex node
//     of its track before it, and similarly as after.
//   - before and after are null at the first and at the last frame.

struct GNode
{
    enum Kind
    {
        EdgeCell,     // an inbetween open edge: ref = index in Input::rawEdges
        KeyEdge,      // a key edge: ref = its id
        VertexCell,   // an inbetween vertex: ref = its id (a ring of its own if it is the whole cycle: previous = next = itself)
        KeyVertex,    // a key vertex: see vsrc
        ClosedCell,   // an inbetween closed edge: ref = index in Input::rawClosed. A ring of its own (previous = next = itself)
        KeyClosedEdge // a closed key edge: ref = its id. A ring of its own (previous = next = itself)
    };

    Kind kind;
    int ref;
    bool side;        // EdgeCell, KeyEdge: the ring goes along it in its own direction
    // KeyVertex: how to find it. 0: the end vertex of the key halfedge (ref, side); 1: its start vertex;
    // 2: the vertex after the inbetween vertex ref; 3: the key vertex whose id is ref (a ring of its own if it
    // is the whole cycle: previous = next = itself)
    int vsrc;
    int rank;         // KeyEdge, KeyVertex: the frame they are at
    int previous;
    int next;
    int before;
    int after;

    GNode() : kind(EdgeCell), ref(-1), side(true), vsrc(0), rank(-1), previous(-1), next(-1), before(-1), after(-1) {}
};

namespace detail
{

class LayerGridBuilder
{
public:
    LayerGridBuilder(const Input & in, const CyclePlan & plan, std::vector<GNode> & nodes, std::string & why) :
        in_(in), plan_(plan), nodes_(nodes), why_(why)
    {
        for(std::size_t k = 0; k < in.rawVertices.size(); ++k)
            cellIndex_[in.rawVertices[k].id] = static_cast<int>(k);
    }

    bool run(int & root)
    {
        nodes_.clear();
        root = -1;
        const int numLayers = static_cast<int>(plan_.layers.size());
        if(numLayers < 1 || numLayers != in_.lastRank || plan_.shifts.size() != plan_.layers.size())
            return fail("the plan does not go from the first frame to the last one");

        // First layer
        const std::vector<Step> & ring0 = plan_.layers[0];
        const int n0 = static_cast<int>(ring0.size());
        if(n0 == 0)
            return fail("empty ring");
        std::vector<int> itemNode(static_cast<std::size_t>(n0));
        std::vector<int> junctionNode(static_cast<std::size_t>(n0));
        std::vector<int> junctionCell(static_cast<std::size_t>(n0));
        for(int k = 0; k < n0; ++k)
        {
            const Step & s = ring0[static_cast<std::size_t>(k)];
            if(!validEdge(s) || edge(s).nearRank != 0)
                return fail("an edge of the first ring does not start at the first frame");
            itemNode[static_cast<std::size_t>(k)] = add(GNode::EdgeCell, s.edge, s.side, -1);
        }
        for(int k = 0; k < n0; ++k)
        {
            const Step & s = ring0[static_cast<std::size_t>(k)];
            const Step & p = ring0[static_cast<std::size_t>((k + n0 - 1) % n0)];
            const int c = cellAt(s, true, 0);
            if(c < 0 || c != cellAt(p, false, 0))
                return fail("two consecutive edges of the first ring do not share their vertex");
            junctionCell[static_cast<std::size_t>(k)] = c;
            const int v = add(GNode::VertexCell, c, true, -1);
            junctionNode[static_cast<std::size_t>(k)] = v;
            nodes_[static_cast<std::size_t>(v)].previous = itemNode[static_cast<std::size_t>((k + n0 - 1) % n0)];
            nodes_[static_cast<std::size_t>(v)].next = itemNode[static_cast<std::size_t>(k)];
        }
        setEdgePointers(0, ring0, itemNode, junctionNode);
        root = itemNode[0];
        firstItems_ = itemNode;
        firstJoints_ = junctionNode;

        for(int i = 0; i + 1 < numLayers; ++i)
        {
            if(!transition(i, itemNode, junctionNode, junctionCell))
                return false;
        }
        lastItems_ = itemNode;
        lastJoints_ = junctionNode;

        // Everything has to be linked in space
        for(std::size_t k = 0; k < nodes_.size(); ++k)
        {
            if(nodes_[k].previous < 0 || nodes_[k].next < 0)
                return fail("a node has no neighbour");
        }
        return true;
    }

    // The nodes of the first and of the last ring, in the order of the plan: the edge nodes, and for each of
    // them the vertex node before it (the junction between it and the previous edge). To join the stages of a
    // staged cycle.
    const std::vector<int> & firstItems() const { return firstItems_; }
    const std::vector<int> & firstJoints() const { return firstJoints_; }
    const std::vector<int> & lastItems() const { return lastItems_; }
    const std::vector<int> & lastJoints() const { return lastJoints_; }

private:
    const Input & in_;
    const CyclePlan & plan_;
    std::vector<GNode> & nodes_;
    std::string & why_;
    std::map<int,int> cellIndex_;
    std::vector<int> firstItems_, firstJoints_, lastItems_, lastJoints_;

    // One unit of the key cycle at the frame between two layers
    struct Unit
    {
        bool isLong;
        int aItem;      // index of the edge of the ring before, to which it belongs
        Half half;
        Unit() : isLong(false), aItem(-1) {}
    };

    bool fail(const char * why)
    {
        why_ = why;
        return false;
    }

    int add(GNode::Kind kind, int ref, bool side, int rank)
    {
        GNode n;
        n.kind = kind;
        n.ref = ref;
        n.side = side;
        n.rank = rank;
        nodes_.push_back(n);
        return static_cast<int>(nodes_.size()) - 1;
    }

    bool validEdge(const Step & s) const
    {
        return s.edge >= 0 && s.edge < static_cast<int>(in_.rawEdges.size());
    }

    const OpenEdge & edge(const Step & s) const
    {
        return in_.rawEdges[static_cast<std::size_t>(s.edge)];
    }

    const VertexLink * cellInfo(int id) const
    {
        const std::map<int,int>::const_iterator it = cellIndex_.find(id);
        return it == cellIndex_.end() ? 0 : &in_.rawVertices[static_cast<std::size_t>(it->second)];
    }

    int cellAt(const Step & s, bool atStart, int layer) const
    {
        return layerCellAt(in_, cellIndex_, edge(s), s.side, atStart, layer);
    }

    // next of an edge: the first node of the track of its end vertex, previous: the last one of its start vertex
    void setEdgePointers(int layer, const std::vector<Step> & ring, const std::vector<int> & itemNode,
                         const std::vector<int> & junctionNode)
    {
        const int n = static_cast<int>(ring.size());
        for(int k = 0; k < n; ++k)
        {
            const OpenEdge & e = edge(ring[static_cast<std::size_t>(k)]);
            GNode & node = nodes_[static_cast<std::size_t>(itemNode[static_cast<std::size_t>(k)])];
            if(e.nearRank == layer)
                node.next = junctionNode[static_cast<std::size_t>((k + 1) % n)];
            if(e.farRank == layer + 1)
                node.previous = junctionNode[static_cast<std::size_t>(k)];
        }
    }

    bool transition(int i, std::vector<int> & itemNode, std::vector<int> & junctionNode, std::vector<int> & junctionCell)
    {
        const std::vector<Step> & A = plan_.layers[static_cast<std::size_t>(i)];
        const std::vector<Step> & B = plan_.layers[static_cast<std::size_t>(i) + 1];
        const int nA = static_cast<int>(A.size());
        const int nB = static_cast<int>(B.size());
        if(nB == 0)
            return fail("empty ring");
        for(int f = 0; f < nB; ++f)
        {
            if(!validEdge(B[static_cast<std::size_t>(f)]))
                return fail("bad edge");
        }

        // The units of the key cycle at the frame i+1. An edge of the ring before which ends on a key vertex has
        // none (collapsedA): that key vertex is the one between the units around it.
        std::vector<Unit> U;
        std::vector<int> firstUnitA(static_cast<std::size_t>(nA), -1);
        std::vector<char> collapsedA(static_cast<std::size_t>(nA), 0);
        for(int k = 0; k < nA; ++k)
        {
            const OpenEdge & e = edge(A[static_cast<std::size_t>(k)]);
            firstUnitA[static_cast<std::size_t>(k)] = static_cast<int>(U.size());
            if(e.farRank > i + 1)
            {
                Unit u;
                u.isLong = true;
                u.aItem = k;
                U.push_back(u);
            }
            else
            {
                const std::vector<Half> after = orientedAfter(e, A[static_cast<std::size_t>(k)].side);
                if(e.farRank != i + 1)
                    return fail("an edge ends at a frame without ending on key edges");
                if(after.empty())
                {
                    if(e.afterVertex < 0)
                        return fail("an edge ends at a frame without ending on key edges or on a key vertex");
                    collapsedA[static_cast<std::size_t>(k)] = 1;
                }
                for(std::size_t q = 0; q < after.size(); ++q)
                {
                    Unit u;
                    u.aItem = k;
                    u.half = after[q];
                    U.push_back(u);
                }
            }
        }
        const int N = static_cast<int>(U.size());
        if(N == 0)
            return fail("all the edges of a ring end on key vertices at a frame");
        const int shift = plan_.shifts[static_cast<std::size_t>(i) + 1];
        if(shift < 0 || shift >= N)
            return fail("bad shift");
        const int s0 = (N - shift) % N;

        // The edges of the next ring cover the units, from the one which has the number s0
        std::vector<int> bItem(static_cast<std::size_t>(N), -1);
        std::vector<char> bStart(static_cast<std::size_t>(N), 0);
        std::vector<int> firstUnitB(static_cast<std::size_t>(nB), -1);
        std::vector<int> lastUnitB(static_cast<std::size_t>(nB), -1);
        std::vector<char> growthB(static_cast<std::size_t>(nB), 0);   // grows from a key vertex: covers no unit
        int pos = 0;
        for(int f = 0; f < nB; ++f)
        {
            const Step & sb = B[static_cast<std::size_t>(f)];
            const OpenEdge & e = edge(sb);
            if(e.nearRank < i + 1)
            {
                const int u = (s0 + pos) % N;
                const Unit & un = U[static_cast<std::size_t>(u)];
                if(pos >= N || !un.isLong || !(A[static_cast<std::size_t>(un.aItem)].edge == sb.edge &&
                                               A[static_cast<std::size_t>(un.aItem)].side == sb.side))
                    return fail("an edge which lives on does not match the previous ring");
                bItem[static_cast<std::size_t>(u)] = f;
                bStart[static_cast<std::size_t>(u)] = 1;
                firstUnitB[static_cast<std::size_t>(f)] = u;
                lastUnitB[static_cast<std::size_t>(f)] = u;
                ++pos;
            }
            else if(e.nearRank == i + 1)
            {
                const std::vector<Half> before = orientedBefore(e, sb.side);
                const int len = static_cast<int>(before.size());
                if(len == 0)
                {
                    if(e.beforeVertex < 0)
                        return fail("an edge starts at a frame without starting on key edges or on a key vertex");
                    growthB[static_cast<std::size_t>(f)] = 1;
                    continue;
                }
                if(pos + len > N)
                    return fail("an edge starts at a frame without starting on key edges");
                for(int q = 0; q < len; ++q)
                {
                    const int u = (s0 + pos + q) % N;
                    const Unit & un = U[static_cast<std::size_t>(u)];
                    if(un.isLong || !(un.half == before[static_cast<std::size_t>(q)]) || bItem[static_cast<std::size_t>(u)] >= 0)
                        return fail("the edges of the ring do not start on the key edges which end the previous ones");
                    bItem[static_cast<std::size_t>(u)] = f;
                    bStart[static_cast<std::size_t>(u)] = (q == 0) ? 1 : 0;
                }
                firstUnitB[static_cast<std::size_t>(f)] = (s0 + pos) % N;
                lastUnitB[static_cast<std::size_t>(f)] = (s0 + pos + len - 1) % N;
                pos += len;
            }
            else
            {
                return fail("an edge of the ring starts before the layer");
            }
        }
        if(pos != N)
            return fail("some key edges are not covered by the next ring");
        std::vector<char> aStart(static_cast<std::size_t>(N), 0);
        for(int k = 0; k < nA; ++k)
        {
            if(!collapsedA[static_cast<std::size_t>(k)])
                aStart[static_cast<std::size_t>(firstUnitA[static_cast<std::size_t>(k)])] = 1;
        }

        // Nodes of the edges of the next ring
        std::vector<int> nodeB(static_cast<std::size_t>(nB));
        for(int f = 0; f < nB; ++f)
        {
            const Step & sb = B[static_cast<std::size_t>(f)];
            if(edge(sb).nearRank < i + 1)
                nodeB[static_cast<std::size_t>(f)] = itemNode[static_cast<std::size_t>(U[static_cast<std::size_t>(firstUnitB[static_cast<std::size_t>(f)])].aItem)];
            else
                nodeB[static_cast<std::size_t>(f)] = add(GNode::EdgeCell, sb.edge, sb.side, -1);
        }

        // Nodes of the key edges
        std::vector<int> tok(static_cast<std::size_t>(N), -1);
        for(int u = 0; u < N; ++u)
        {
            if(!U[static_cast<std::size_t>(u)].isLong)
                tok[static_cast<std::size_t>(u)] = add(GNode::KeyEdge, U[static_cast<std::size_t>(u)].half.edge,
                                                      U[static_cast<std::size_t>(u)].half.side, i + 1);
        }

        // Nodes of the key vertices (a junction between two long edges whose vertex goes on living has none)
        std::vector<int> kv(static_cast<std::size_t>(N), -1);
        std::vector<char> reused(static_cast<std::size_t>(N), 0);
        for(int u = 0; u < N; ++u)
        {
            const int p = (u + N - 1) % N;
            const Unit & cu = U[static_cast<std::size_t>(u)];
            const Unit & pu = U[static_cast<std::size_t>(p)];
            int ca = -1;
            if(aStart[static_cast<std::size_t>(u)])
                ca = junctionCell[static_cast<std::size_t>(cu.aItem)];
            if(cu.isLong && pu.isLong)
            {
                const int cb = cellAt(B[static_cast<std::size_t>(bItem[static_cast<std::size_t>(u)])], true, i + 1);
                const VertexLink * info = cellInfo(ca);
                if(cb < 0 || !info)
                    return fail("a vertex is missing");
                if(ca == cb && info->farRank > i + 1)
                {
                    reused[static_cast<std::size_t>(u)] = 1;
                    continue;
                }
                kv[static_cast<std::size_t>(u)] = add(GNode::KeyVertex, ca, true, i + 1);
                nodes_[static_cast<std::size_t>(kv[static_cast<std::size_t>(u)])].vsrc = 2;
            }
            else if(!cu.isLong)
            {
                kv[static_cast<std::size_t>(u)] = add(GNode::KeyVertex, cu.half.edge, cu.half.side, i + 1);
                nodes_[static_cast<std::size_t>(kv[static_cast<std::size_t>(u)])].vsrc = 1;
            }
            else
            {
                kv[static_cast<std::size_t>(u)] = add(GNode::KeyVertex, pu.half.edge, pu.half.side, i + 1);
                nodes_[static_cast<std::size_t>(kv[static_cast<std::size_t>(u)])].vsrc = 0;
            }
        }

        // Vertex tracks of the next ring
        std::vector<int> newJunctionNode(static_cast<std::size_t>(nB), -1);
        std::vector<int> newJunctionCell(static_cast<std::size_t>(nB), -1);
        for(int f = 0; f < nB; ++f)
        {
            const int u = firstUnitB[static_cast<std::size_t>(f)];
            const Step & sb = B[static_cast<std::size_t>(f)];
            const Step & pb = B[static_cast<std::size_t>((f + nB - 1) % nB)];
            const int cb = cellAt(sb, true, i + 1);
            if(cb < 0 || cb != cellAt(pb, false, i + 1))
                return fail("two consecutive edges of a ring do not share their vertex");
            if(u >= 0 && reused[static_cast<std::size_t>(u)])
            {
                const int j = junctionNode[static_cast<std::size_t>(U[static_cast<std::size_t>(u)].aItem)];
                if(nodes_[static_cast<std::size_t>(j)].previous != nodeB[static_cast<std::size_t>((f + nB - 1) % nB)] ||
                   nodes_[static_cast<std::size_t>(j)].next != nodeB[static_cast<std::size_t>(f)])
                    return fail("a vertex which goes on living has different neighbours");
                newJunctionNode[static_cast<std::size_t>(f)] = j;
                newJunctionCell[static_cast<std::size_t>(f)] = cb;
            }
            else
            {
                const VertexLink * info = cellInfo(cb);
                if(!info || info->nearRank != i + 1)
                    return fail("a vertex does not start at the frame at which its edges change");
                const int v = add(GNode::VertexCell, cb, true, -1);
                nodes_[static_cast<std::size_t>(v)].previous = nodeB[static_cast<std::size_t>((f + nB - 1) % nB)];
                nodes_[static_cast<std::size_t>(v)].next = nodeB[static_cast<std::size_t>(f)];
                newJunctionNode[static_cast<std::size_t>(f)] = v;
                newJunctionCell[static_cast<std::size_t>(f)] = cb;
            }
        }

        // Pointers of the key vertices and of the vertices before and after them
        for(int u = 0; u < N; ++u)
        {
            const int k = kv[static_cast<std::size_t>(u)];
            if(k < 0)
                continue;
            const int p = (u + N - 1) % N;
            const Unit & cu = U[static_cast<std::size_t>(u)];
            const Unit & pu = U[static_cast<std::size_t>(p)];
            GNode & node = nodes_[static_cast<std::size_t>(k)];
            node.previous = pu.isLong ? itemNode[static_cast<std::size_t>(pu.aItem)] : tok[static_cast<std::size_t>(p)];
            node.next = cu.isLong ? itemNode[static_cast<std::size_t>(cu.aItem)] : tok[static_cast<std::size_t>(u)];
            if(aStart[static_cast<std::size_t>(u)])
            {
                const int j = junctionNode[static_cast<std::size_t>(cu.aItem)];
                const VertexLink * info = cellInfo(junctionCell[static_cast<std::size_t>(cu.aItem)]);
                if(!info || info->farRank != i + 1)
                    return fail("a vertex goes on living at a frame at which its edges change");
                node.before = j;
                nodes_[static_cast<std::size_t>(j)].after = k;
                // The edges of the ring before which end on this key vertex, just before the edge of the unit
                // (and the vertices between them): they end on it too
                for(int step = 1; step < nA; ++step)
                {
                    const int c = ((cu.aItem - step) % nA + nA) % nA;
                    if(!collapsedA[static_cast<std::size_t>(c)])
                        break;
                    const VertexLink * ci = cellInfo(junctionCell[static_cast<std::size_t>(c)]);
                    if(!ci || ci->farRank != i + 1)
                        return fail("a vertex goes on living at a frame at which its edges change");
                    nodes_[static_cast<std::size_t>(junctionNode[static_cast<std::size_t>(c)])].after = k;
                    nodes_[static_cast<std::size_t>(itemNode[static_cast<std::size_t>(c)])].after = k;
                }
            }
            else
            {
                node.before = itemNode[static_cast<std::size_t>(cu.aItem)];
            }
            if(bStart[static_cast<std::size_t>(u)])
            {
                // The edges of the next ring which grow from this key vertex, just before the edge of the unit
                // (and the vertices between them), start from it too: the first vertex is the one which it
                // has as after, since the edge before it goes on through it
                const int f = bItem[static_cast<std::size_t>(u)];
                int firstG = f;
                for(int step = 1; step < nB; ++step)
                {
                    const int g = ((f - step) % nB + nB) % nB;
                    if(!growthB[static_cast<std::size_t>(g)])
                        break;
                    firstG = g;
                }
                const int j = newJunctionNode[static_cast<std::size_t>(firstG)];
                node.after = j;
                nodes_[static_cast<std::size_t>(j)].before = k;
                if(firstG != f)
                {
                    for(int g = firstG; g != f; g = (g + 1) % nB)
                    {
                        nodes_[static_cast<std::size_t>(newJunctionNode[static_cast<std::size_t>(g)])].before = k;
                        nodes_[static_cast<std::size_t>(nodeB[static_cast<std::size_t>(g)])].before = k;
                    }
                    nodes_[static_cast<std::size_t>(newJunctionNode[static_cast<std::size_t>(f)])].before = k;
                }
            }
            else
            {
                node.after = nodeB[static_cast<std::size_t>(bItem[static_cast<std::size_t>(u)])];
            }
        }

        // Pointers of the key edges
        for(int u = 0; u < N; ++u)
        {
            const int t = tok[static_cast<std::size_t>(u)];
            if(t < 0)
                continue;
            const int a = kv[static_cast<std::size_t>(u)];
            const int b = kv[static_cast<std::size_t>((u + 1) % N)];
            if(a < 0 || b < 0)
                return fail("a key edge has no vertex");
            GNode & node = nodes_[static_cast<std::size_t>(t)];
            node.previous = a;
            node.next = b;
            node.before = itemNode[static_cast<std::size_t>(U[static_cast<std::size_t>(u)].aItem)];
            node.after = nodeB[static_cast<std::size_t>(bItem[static_cast<std::size_t>(u)])];
        }

        // In time, the edges (those which end on, or grow from, a key vertex have been done above)
        for(int k = 0; k < nA; ++k)
        {
            if(edge(A[static_cast<std::size_t>(k)]).farRank == i + 1 && !collapsedA[static_cast<std::size_t>(k)])
            {
                const int u = firstUnitA[static_cast<std::size_t>(k)];
                nodes_[static_cast<std::size_t>(itemNode[static_cast<std::size_t>(k)])].after = tok[static_cast<std::size_t>(u)];
            }
        }
        for(int f = 0; f < nB; ++f)
        {
            if(edge(B[static_cast<std::size_t>(f)]).nearRank == i + 1 && !growthB[static_cast<std::size_t>(f)])
                nodes_[static_cast<std::size_t>(nodeB[static_cast<std::size_t>(f)])].before =
                        tok[static_cast<std::size_t>(lastUnitB[static_cast<std::size_t>(f)])];
        }

        setEdgePointers(i + 1, B, nodeB, newJunctionNode);
        itemNode = nodeB;
        junctionNode = newJunctionNode;
        junctionCell = newJunctionCell;
        return true;
    }
};

} // namespace detail

namespace detail
{

// What VPaint does with the nodes of an animated cycle (AnimatedCycle::getNode(), AnimatedCycleNode::next(time),
// previous(time)), on the grid of GNode. The times are doubled, so that they are integers: 2*i is the frame
// i, 2*i+1 is the middle of the layer between the frames i and i+1.
class GridSim
{
public:
    GridSim(const Input & in, const std::vector<GNode> & nodes) : in_(in), nodes_(nodes)
    {
        for(std::size_t k = 0; k < in.rawVertices.size(); ++k)
            cellIndex_[in.rawVertices[k].id] = static_cast<int>(k);
    }

    int size() const { return static_cast<int>(nodes_.size()); }

    bool isEdge(int n) const
    {
        const GNode::Kind k = nodes_[static_cast<std::size_t>(n)].kind;
        return k == GNode::EdgeCell || k == GNode::KeyEdge || k == GNode::ClosedCell || k == GNode::KeyClosedEdge;
    }
    bool isKey(int n) const
    {
        const GNode::Kind k = nodes_[static_cast<std::size_t>(n)].kind;
        return k == GNode::KeyEdge || k == GNode::KeyVertex || k == GNode::KeyClosedEdge;
    }
    // A ring of a single node: an inbetween closed edge, a closed key edge, or a vertex which is the whole cycle
    bool selfLoop(int n) const
    {
        return nodes_[static_cast<std::size_t>(n)].previous == n && nodes_[static_cast<std::size_t>(n)].next == n;
    }
    // The life of a node (a key node lives at one frame: lo == hi). False if the node refers to something unknown.
    bool life(int n, int & lo, int & hi) const
    {
        const GNode & g = nodes_[static_cast<std::size_t>(n)];
        if(g.kind == GNode::EdgeCell)
        {
            if(g.ref < 0 || g.ref >= static_cast<int>(in_.rawEdges.size()))
                return false;
            lo = in_.rawEdges[static_cast<std::size_t>(g.ref)].nearRank;
            hi = in_.rawEdges[static_cast<std::size_t>(g.ref)].farRank;
            return true;
        }
        if(g.kind == GNode::VertexCell)
        {
            const std::map<int,int>::const_iterator it = cellIndex_.find(g.ref);
            if(it == cellIndex_.end())
                return false;
            lo = in_.rawVertices[static_cast<std::size_t>(it->second)].nearRank;
            hi = in_.rawVertices[static_cast<std::size_t>(it->second)].farRank;
            return true;
        }
        if(g.kind == GNode::ClosedCell)
        {
            if(g.ref < 0 || g.ref >= static_cast<int>(in_.rawClosed.size()))
                return false;
            lo = in_.rawClosed[static_cast<std::size_t>(g.ref)].nearRank;
            hi = in_.rawClosed[static_cast<std::size_t>(g.ref)].farRank;
            return true;
        }
        lo = hi = g.rank;
        return true;
    }
    bool exists(int n, int t2) const
    {
        int lo = 0, hi = 0;
        if(!life(n, lo, hi))
            return false;
        return isKey(n) ? (t2 == 2 * lo) : (2 * lo < t2 && t2 < 2 * hi);
    }
    // as Cell::isAfter(): the cell is entirely after the time
    bool isAfter(int n, int t2) const
    {
        int lo = 0, hi = 0;
        if(!life(n, lo, hi))
            return false;
        return isKey(n) ? (2 * lo > t2) : (2 * lo >= t2);
    }
    int getNode(int start, int t2) const
    {
        int res = start;
        for(int guard = 0; res >= 0 && guard <= size(); ++guard)
        {
            if(exists(res, t2))
                return res;
            res = isAfter(res, t2) ? nodes_[static_cast<std::size_t>(res)].before : nodes_[static_cast<std::size_t>(res)].after;
        }
        return -1;
    }
    // Only the nodes of inbetween open edges walk along the nodes of the tracks of their vertices
    int next(int n, int t2) const
    {
        int res = nodes_[static_cast<std::size_t>(n)].next;
        if(nodes_[static_cast<std::size_t>(n)].kind == GNode::EdgeCell)
        {
            for(int guard = 0; res >= 0 && !exists(res, t2) && guard <= size(); ++guard)
                res = nodes_[static_cast<std::size_t>(res)].after;
        }
        return res;
    }
    int previous(int n, int t2) const
    {
        int res = nodes_[static_cast<std::size_t>(n)].previous;
        if(nodes_[static_cast<std::size_t>(n)].kind == GNode::EdgeCell)
        {
            for(int guard = 0; res >= 0 && !exists(res, t2) && guard <= size(); ++guard)
                res = nodes_[static_cast<std::size_t>(res)].before;
        }
        return res;
    }

private:
    const Input & in_;
    const std::vector<GNode> & nodes_;
    std::map<int,int> cellIndex_;
};

} // namespace detail

// The checks which VPaint relies on, so that a grid which would break it (null pointers, rings which do not
// close, nodes which live outside of the face, a track which is not followed) is never created.
inline bool validateLayerGrid(const Input & in, const std::vector<GNode> & nodes, int root, std::string & why)
{
    using namespace detail;
    const int N = static_cast<int>(nodes.size());
    const int L = in.lastRank;
    if(N == 0 || root < 0 || root >= N || L < 1)
    {
        why = "empty grid";
        return false;
    }
    GridSim sim(in, nodes);
    for(int n = 0; n < N; ++n)
    {
        const GNode & g = nodes[static_cast<std::size_t>(n)];
        const int p[4] = { g.previous, g.next, g.before, g.after };
        for(int q = 0; q < 4; ++q)
        {
            if(p[q] < -1 || p[q] >= N)
            {
                why = "a pointer of a node is out of range";
                return false;
            }
        }
        if(g.previous < 0 || g.next < 0)
        {
            why = "a node has no neighbour";
            return false;
        }
        if(sim.selfLoop(n))
        {
            if(g.kind == GNode::EdgeCell || g.kind == GNode::KeyEdge)
            {
                why = "an open edge is a ring of its own";
                return false;
            }
        }
        else if(g.kind == GNode::ClosedCell || g.kind == GNode::KeyClosedEdge ||
                sim.isEdge(n) == sim.isEdge(g.next) || sim.isEdge(n) == sim.isEdge(g.previous))
        {
            why = "edges and vertices do not alternate";
            return false;
        }
        int lo = 0, hi = 0;
        if(!sim.life(n, lo, hi))
        {
            why = "a node refers to an unknown cell";
            return false;
        }
        if(sim.isKey(n))
        {
            if(lo < 1 || lo > L - 1 || g.before < 0 || g.after < 0)
            {
                why = "a key node is not between two layers";
                return false;
            }
        }
        else
        {
            if(lo < 0 || hi > L || lo >= hi)
            {
                why = "a cell does not live inside the lifespan of the face";
                return false;
            }
            if((g.before < 0) != (lo == 0) || (g.after < 0) != (hi == L))
            {
                why = "the first and the last nodes of an animated cycle do not match the lifespan of the face";
                return false;
            }
        }
        int l2 = 0, h2 = 0;
        if(g.before >= 0)
        {
            if(!sim.life(g.before, l2, h2) || h2 > lo)
            {
                why = "a node before another one does not come before it";
                return false;
            }
        }
        if(g.after >= 0)
        {
            if(!sim.life(g.after, l2, h2) || l2 < hi)
            {
                why = "a node after another one does not come after it";
                return false;
            }
        }
        if(g.kind == GNode::KeyEdge)
        {
            const GNode & a = nodes[static_cast<std::size_t>(g.previous)];
            const GNode & b = nodes[static_cast<std::size_t>(g.next)];
            if(a.kind != GNode::KeyVertex || b.kind != GNode::KeyVertex || a.next != n || b.previous != n)
            {
                why = "the vertices of a key edge do not point to it";
                return false;
            }
        }
    }

    // Everything can be reached from the root, with the four pointers (as the animated cycles are copied)
    {
        std::vector<char> seen(static_cast<std::size_t>(N), 0);
        std::vector<int> todo(1, root);
        seen[static_cast<std::size_t>(root)] = 1;
        int count = 1;
        while(!todo.empty())
        {
            const int n = todo.back();
            todo.pop_back();
            const GNode & g = nodes[static_cast<std::size_t>(n)];
            const int p[4] = { g.previous, g.next, g.before, g.after };
            for(int q = 0; q < 4; ++q)
            {
                if(p[q] >= 0 && !seen[static_cast<std::size_t>(p[q])])
                {
                    seen[static_cast<std::size_t>(p[q])] = 1;
                    ++count;
                    todo.push_back(p[q]);
                }
            }
        }
        if(count != N)
        {
            why = "some nodes cannot be reached";
            return false;
        }
    }

    // The ring, between the frames and at the frames: it has to close, to alternate, to contain all
    // the nodes which exist, and not to depend on the node from which it is walked
    std::vector<int> starts;
    starts.push_back(root);
    if(N <= 500)
    {
        for(int k = 0; k < N; ++k)
            starts.push_back(k);
    }
    else
    {
        for(int k = 0; k < 12; ++k)
            starts.push_back(static_cast<int>((static_cast<long>(k) * N) / 12));
    }
    for(int t2 = 1; t2 < 2 * L; ++t2)
    {
        int alive = 0;
        for(int n = 0; n < N; ++n)
            alive += sim.exists(n, t2) ? 1 : 0;
        for(std::size_t si = 0; si < starts.size(); ++si)
        {
            const int node = sim.getNode(starts[si], t2);
            if(node < 0)
            {
                why = "there is no node at some time";
                return false;
            }
            const int first = sim.isEdge(node) ? node : sim.next(node, t2);
            if(first < 0 || !sim.exists(first, t2))
            {
                why = "the ring cannot be entered";
                return false;
            }
            int cur = first;
            int count = 0;
            for(;;)
            {
                const int nx = sim.next(cur, t2);
                ++count;
                if(nx < 0 || !sim.exists(nx, t2) || sim.previous(nx, t2) != cur || count > N ||
                   (nx == cur ? !sim.selfLoop(cur) : sim.isEdge(nx) == sim.isEdge(cur)))
                {
                    why = "the ring does not close at some time";
                    return false;
                }
                cur = nx;
                if(cur == first)
                    break;
            }
            if(count != alive)
            {
                why = "some nodes which exist at a time are not in the ring";
                return false;
            }
        }
    }
    return true;
}

// Build the nodes for the plan (kind LayeredRing). root: the node to start from. If it fails, why tells why.
// The result is checked (validateLayerGrid()): a grid which is returned can be used.
inline bool buildLayerGrid(const Input & in, const CyclePlan & plan, std::vector<GNode> & nodes, int & root,
                           std::string & why)
{
    detail::LayerGridBuilder builder(in, plan, nodes, why);
    if(!builder.run(root))
        return false;
    if(!validateLayerGrid(in, nodes, root, why))
    {
        nodes.clear();
        root = -1;
        return false;
    }
    return true;
}


// ------------------------------ Staged cycles -------------------------------
//
// The boundary of an inbetween face may change its nature on the way from a key face to the other one: a ring of
// inbetween open edges which shrinks into a point, a point which grows into a ring again, a ring which becomes a
// closed curve, ... None of the plans above can follow that, since each of them has a single kind of inbetween
// cells from the first frame to the last one. A staged cycle is a sequence of stages. A stage is
//
//   - a ring of inbetween open edges (with the layers of LayerSearch: it may go through keyframes),
//   - or a single inbetween closed edge,
//   - or a single inbetween vertex (the face is reduced to a point).
//
// Two consecutive stages meet at a frame where the boundary of the face is made of key cells only (a "key cycle":
// a single key vertex, a single closed key edge, or a ring of open key edges), the same way an inbetween edge which
// has been keyframed is made of two inbetween edges and a key edge. It is still a single inbetween face.
//
// The search (findStagedPlan()) is a breadth-first search over the key cycles at which the boundary may change
// its nature: the cycle of the first face, the cycles at the ends of the inbetween closed edges, the key vertices
// at the ends of the inbetween vertices and of the inbetween edges with no key edge at one end, and the cycle of
// the last face. An arc of the search is a closed edge, a vertex, or a ring (found by findLayeredPlan() on the part
// of the data which goes from a frame to another one).

namespace detail
{

inline Cyc stageReversed(const Cyc & c)
{
    Cyc r = c;
    if(c.kind == ClosedEdgeCycle)
    {
        for(std::size_t k = 0; k < c.halves.size(); ++k)
            r.halves[k] = flipped(c.halves[k]);
    }
    else if(c.kind == EdgeListCycle)
    {
        const std::size_t n = c.halves.size();
        r.halves = reversedHalves(c.halves);
        if(c.startVertices.size() == n)
        {
            for(std::size_t k = 0; k < n; ++k)
                r.startVertices[k] = c.startVertices[(n - k) % n];
        }
    }
    return r;
}

// Do `a` and `b` go along the same key cells (from some starting point, in one of the two directions)? `reversed`
// is true if `a` goes the other way around than `b`.
inline bool stageSame(const Cyc & a, const Cyc & b, bool & reversed)
{
    reversed = false;
    if(a.kind != b.kind)
        return false;
    if(a.kind == VertexCycle)
        return a.vertex == b.vertex;
    if(a.halves.size() != b.halves.size() || a.halves.empty())
        return false;
    if(a.kind == ClosedEdgeCycle)
    {
        if(a.halves[0].edge != b.halves[0].edge)
            return false;
        reversed = (a.halves[0].side != b.halves[0].side);
        return true;
    }
    const std::size_t n = a.halves.size();
    for(int dir = 0; dir < 2; ++dir)
    {
        const std::vector<Half> h = (dir == 0) ? b.halves : reversedHalves(b.halves);
        for(std::size_t r = 0; r < n; ++r)
        {
            bool same = true;
            for(std::size_t q = 0; q < n && same; ++q)
                same = (a.halves[q] == h[(q + r) % n]);
            if(same)
            {
                reversed = (dir == 1);
                return true;
            }
        }
    }
    return false;
}

// Identifies a key cycle at a frame, whatever its starting point and its direction
inline std::vector<int> stageKey(const Cyc & c, int rank)
{
    std::vector<int> key;
    key.push_back(rank);
    key.push_back(static_cast<int>(c.kind));
    if(c.kind == VertexCycle)
    {
        key.push_back(c.vertex);
        return key;
    }
    if(c.kind == ClosedEdgeCycle)
    {
        key.push_back(c.halves.empty() ? -1 : c.halves[0].edge);
        return key;
    }
    std::vector<int> best;
    const std::size_t n = c.halves.size();
    for(int dir = 0; dir < 2; ++dir)
    {
        const std::vector<Half> h = (dir == 0) ? c.halves : reversedHalves(c.halves);
        for(std::size_t r = 0; r < n; ++r)
        {
            std::vector<int> seq;
            for(std::size_t q = 0; q < n; ++q)
            {
                const Half & x = h[(q + r) % n];
                seq.push_back(x.edge * 2 + (x.side ? 1 : 0));
            }
            if(best.empty() || seq < best)
                best = seq;
        }
    }
    key.insert(key.end(), best.begin(), best.end());
    return key;
}

// The cycle `like`, read from the starting point and in the direction which make its halfedges `seq`. False if
// there are none.
inline bool stageOriented(const Cyc & like, const std::vector<Half> & seq, Cyc & out)
{
    if(like.kind != EdgeListCycle || like.halves.size() != seq.size() || seq.empty() ||
       like.startVertices.size() != like.halves.size())
        return false;
    const std::size_t n = seq.size();
    for(int dir = 0; dir < 2; ++dir)
    {
        const Cyc c = (dir == 0) ? like : stageReversed(like);
        for(std::size_t r = 0; r < n; ++r)
        {
            bool same = true;
            for(std::size_t q = 0; q < n && same; ++q)
                same = (c.halves[(q + r) % n] == seq[q]);
            if(!same)
                continue;
            out = Cyc();
            out.kind = EdgeListCycle;
            out.vertex = like.vertex;
            for(std::size_t q = 0; q < n; ++q)
            {
                out.halves.push_back(c.halves[(q + r) % n]);
                out.startVertices.push_back(c.startVertices[(q + r) % n]);
            }
            return true;
        }
    }
    return false;
}

// The edges of the input which a ring stage between the ranks r0 and r1 can use: they live between the two
// frames. An edge which starts from a key vertex (it covers no key edge) is only possible if the stage starts with
// that vertex (or at the very first frame), and an edge which ends on a key vertex only if the stage ends with it
// (or at the very last frame): in the middle, the key cycle is a ring of key edges.
inline std::vector<int> stageEdgeMap(const Input & in, int r0, int r1, bool zeroStart, bool zeroEnd)
{
    std::vector<int> map;
    for(std::size_t k = 0; k < in.rawEdges.size(); ++k)
    {
        const OpenEdge & e = in.rawEdges[k];
        if(e.nearRank < r0 || e.farRank > r1 || e.farRank <= e.nearRank)
            continue;
        if(e.before.empty() && e.nearRank == r0 && !zeroStart && r0 != 0)
            continue;
        if(e.after.empty() && e.farRank == r1 && !zeroEnd && r1 != in.lastRank)
            continue;
        map.push_back(static_cast<int>(k));
    }
    return map;
}

// The input of a ring stage between the ranks r0 and r1: ranks start from 0, and the inbetween vertices which do
// not live between the two frames are not there (an edge which needs one cannot be used)
inline Input stageSubInput(const Input & in, int r0, int r1, const std::vector<int> & edgeMap)
{
    Input sub;
    sub.lastRank = r1 - r0;
    for(std::size_t k = 0; k < edgeMap.size(); ++k)
    {
        OpenEdge e = in.rawEdges[static_cast<std::size_t>(edgeMap[k])];
        e.nearRank -= r0;
        e.farRank -= r0;
        sub.rawEdges.push_back(e);
    }
    for(std::size_t k = 0; k < in.rawVertices.size(); ++k)
    {
        VertexLink v = in.rawVertices[k];
        if(v.nearRank < r0 || v.farRank > r1 || v.farRank <= v.nearRank)
            continue;
        v.nearRank -= r0;
        v.farRank -= r0;
        sub.rawVertices.push_back(v);
    }
    return sub;
}

struct Waypoint
{
    Cyc cyc;
    int rank;
    Waypoint() : rank(0) {}
};

// The key cycles at which a staged cycle may go from a stage to another one (see above), between the first
// frame and the last one
inline void stageWaypoints(const Input & in, std::vector<Waypoint> & out)
{
    std::set< std::vector<int> > seen;
    const int L = in.lastRank;
    struct Adder
    {
        std::set< std::vector<int> > & seen;
        std::vector<Waypoint> & out;
        int L;
        Adder(std::set< std::vector<int> > & s, std::vector<Waypoint> & o, int l) : seen(s), out(o), L(l) {}
        void operator()(const Cyc & c, int rank)
        {
            if(rank <= 0 || rank >= L)
                return;
            if(c.kind == EdgeListCycle && c.startVertices.size() != c.halves.size())
                return;
            if(seen.insert(stageKey(c, rank)).second)
            {
                Waypoint w;
                w.cyc = c;
                w.rank = rank;
                out.push_back(w);
            }
        }
    } add(seen, out, L);

    Cyc v;
    v.kind = VertexCycle;
    for(std::size_t k = 0; k < in.rawClosed.size(); ++k)
    {
        const ClosedEdge & c = in.rawClosed[k];
        add(c.before, c.nearRank);
        add(c.after, c.farRank);
    }
    for(std::size_t k = 0; k < in.rawVertices.size(); ++k)
    {
        const VertexLink & x = in.rawVertices[k];
        if(x.nearRank < 0 || x.farRank <= x.nearRank)
            continue;
        v.vertex = x.beforeVertex;
        add(v, x.nearRank);
        v.vertex = x.afterVertex;
        add(v, x.farRank);
    }
    for(std::size_t k = 0; k < in.rawEdges.size(); ++k)
    {
        const OpenEdge & e = in.rawEdges[k];
        if(e.before.empty() && e.beforeVertex >= 0)
        {
            v.vertex = e.beforeVertex;
            add(v, e.nearRank);
        }
        if(e.after.empty() && e.afterVertex >= 0)
        {
            v.vertex = e.afterVertex;
            add(v, e.farRank);
        }
    }
}

struct StageState
{
    Cyc cyc;          // the key cycle, as the animated cycle goes along it
    int rank;
    int parent;       // index of the state before
    int depth;
    bool viaRing;     // the stage which leads to it is a ring
    Stage stage;      // the stage which leads to it
    StageState() : rank(0), parent(-1), depth(0), viaRing(false) {}
};

} // namespace detail

// Find how the cycle c1 of face 1 is connected to the cycle c2 of face 2 by stages of different kinds (kind
// StagedCycle). The data is Input::rawEdges, rawClosed and rawVertices (see above).
inline bool findStagedPlan(const Input & in, const Cyc & c1, const Cyc & c2, CyclePlan & plan)
{
    using namespace detail;
    const int L = in.lastRank;
    if(L < 1)
        return false;
    if((c1.kind == EdgeListCycle && c1.startVertices.size() != c1.halves.size()) ||
       (c2.kind == EdgeListCycle && c2.startVertices.size() != c2.halves.size()))
        return false;

    const std::size_t kMaxStates = 400;
    const int kMaxDepth = 12;
    const int kMaxRingSearches = 600;

    std::vector<Waypoint> way;
    stageWaypoints(in, way);
    std::vector<Waypoint> targets;     // the ring stages go from a frame to one of these
    targets = way;
    {
        Waypoint g;
        g.cyc = c2;
        g.rank = L;
        targets.push_back(g);
    }
    std::sort(targets.begin(), targets.end(), [](const Waypoint & a, const Waypoint & b) { return a.rank < b.rank; });

    std::vector<StageState> states;
    std::set< std::vector<int> > seen;
    {
        StageState s;
        s.cyc = c1;
        states.push_back(s);
        seen.insert(stageKey(c1, 0));
    }
    int goal = -1;
    int ringSearches = 0;

    for(std::size_t head = 0; head < states.size() && goal < 0; ++head)
    {
        if(states.size() > kMaxStates)
            break;
        const StageState cur = states[head];
        if(cur.rank >= L || cur.depth >= kMaxDepth)
            continue;

        // Candidate states reached from this one
        std::vector<StageState> next;

        // A closed inbetween edge
        for(std::size_t k = 0; k < in.rawClosed.size(); ++k)
        {
            const ClosedEdge & c = in.rawClosed[k];
            bool rev = false;
            if(c.nearRank != cur.rank || c.farRank <= c.nearRank || c.farRank > L || !stageSame(cur.cyc, c.before, rev))
                continue;
            StageState s;
            s.cyc = rev ? stageReversed(c.after) : c.after;
            s.rank = c.farRank;
            s.stage.kind = Stage::ClosedStage;
            s.stage.rankFrom = cur.rank;
            s.stage.rankTo = c.farRank;
            s.stage.from = cur.cyc;
            s.stage.to = s.cyc;
            s.stage.cell = static_cast<int>(k);
            s.stage.side = !rev;
            next.push_back(s);
        }

        // An inbetween vertex
        if(cur.cyc.kind == VertexCycle)
        {
            for(std::size_t k = 0; k < in.rawVertices.size(); ++k)
            {
                const VertexLink & v = in.rawVertices[k];
                if(v.nearRank != cur.rank || v.farRank <= v.nearRank || v.farRank > L || v.beforeVertex != cur.cyc.vertex)
                    continue;
                StageState s;
                s.cyc.kind = VertexCycle;
                s.cyc.vertex = v.afterVertex;
                s.rank = v.farRank;
                s.stage.kind = Stage::VertexStage;
                s.stage.rankFrom = cur.rank;
                s.stage.rankTo = v.farRank;
                s.stage.from = cur.cyc;
                s.stage.to = s.cyc;
                s.stage.cell = static_cast<int>(k);
                next.push_back(s);
            }
        }

        // A ring of inbetween open edges (not after another ring: they would be the same stage)
        if(cur.cyc.kind != ClosedEdgeCycle && !(cur.viaRing && cur.cyc.kind == EdgeListCycle) && !in.rawEdges.empty())
        {
            for(std::size_t t = 0; t < targets.size(); ++t)
            {
                const Waypoint & target = targets[t];
                if(target.rank <= cur.rank || target.cyc.kind == ClosedEdgeCycle)
                    continue;
                if(target.rank < L && seen.count(stageKey(target.cyc, target.rank)) != 0)
                    continue;
                if(++ringSearches > kMaxRingSearches)
                    break;
                const std::vector<int> map = stageEdgeMap(in, cur.rank, target.rank, cur.cyc.kind == VertexCycle,
                                                          target.cyc.kind == VertexCycle);
                if(map.empty())
                    continue;
                const Input sub = stageSubInput(in, cur.rank, target.rank, map);
                CyclePlan lp;
                if(!findLayeredPlan(sub, cur.cyc, target.cyc, lp))
                    continue;
                StageState s;
                s.cyc = target.cyc;
                if(target.rank < L && target.cyc.kind == EdgeListCycle)
                {
                    // as the last ring goes along it
                    std::vector<Half> seq;
                    const std::vector<Step> & last = lp.layers.back();
                    bool ok = true;
                    for(std::size_t q = 0; q < last.size() && ok; ++q)
                    {
                        const OpenEdge & e = sub.rawEdges[static_cast<std::size_t>(last[q].edge)];
                        const std::vector<Half> a = orientedAfter(e, last[q].side);
                        if(a.empty())
                            ok = false;
                        seq.insert(seq.end(), a.begin(), a.end());
                    }
                    if(!ok || !stageOriented(target.cyc, seq, s.cyc))
                        continue;
                }
                s.rank = target.rank;
                s.viaRing = true;
                s.stage.kind = Stage::RingStage;
                s.stage.rankFrom = cur.rank;
                s.stage.rankTo = target.rank;
                s.stage.from = cur.cyc;
                s.stage.to = s.cyc;
                s.stage.layers = lp.layers;
                s.stage.shifts = lp.shifts;
                s.stage.edgeMap = map;
                next.push_back(s);
            }
        }

        for(std::size_t k = 0; k < next.size() && goal < 0; ++k)
        {
            StageState & s = next[k];
            bool rev = false;
            const bool isGoal = (s.rank == L) && stageSame(s.cyc, c2, rev);
            if(!isGoal && (s.rank >= L || !seen.insert(stageKey(s.cyc, s.rank)).second))
                continue;
            s.parent = static_cast<int>(head);
            s.depth = cur.depth + 1;
            states.push_back(s);
            if(isGoal)
                goal = static_cast<int>(states.size()) - 1;
        }
    }
    if(goal < 0)
        return false;

    std::vector<Stage> stages;
    for(int s = goal; s > 0; s = states[static_cast<std::size_t>(s)].parent)
        stages.push_back(states[static_cast<std::size_t>(s)].stage);
    std::reverse(stages.begin(), stages.end());
    plan.kind = CyclePlan::StagedCycle;
    plan.stages = stages;
    plan.steps.clear();
    plan.layers.clear();
    plan.shifts.clear();
    plan.index = -1;
    plan.side = true;
    return true;
}

// ---------------------- Nodes of a staged cycle ---------------------------
//
// The nodes of each stage are made as for a layered ring (a ring stage), or are a single node (a closed edge, a
// vertex): see GNode. At the frame between two stages, the nodes of the key cycle K are made, and the pointers
// in time are set as VPaint does when it keyframes an inbetween cell:
//
//   - K is a single key vertex: its node is a ring of its own. The nodes which end there (all the edges and the
//     vertices of the last ring of a ring stage, or the single node of another stage) have it as their after, and
//     it has the first of them as its before. Same, the other way round, for the nodes which start there;
//   - K is a single closed key edge: same, with the inbetween closed edges around it;
//   - K is a ring of key edges (tokens: a key edge node, a key vertex node, ...): next to an inbetween closed edge,
//     all the tokens have it as their before (or after), and it points to the first token (the last one for the edge
//     which follows), as AnimatedCycle::replaceEdges() does when a closed key edge is cut. Next to a ring stage,
//     the tokens are linked as in a transition between two layers (LayerGridBuilder::transition()): the key edges
//     which end an edge of the ring before have it as their before, those which an edge of the ring after covers have
//     it as their after.
//
// Two rings in a row would be a single ring stage (the layers of a ring go through the frames at which the
// boundary is a ring of key edges), so the search never makes them, and neither does this.

namespace detail
{

inline bool stageEqual(const Cyc & a, const Cyc & b)
{
    return a.kind == b.kind && a.vertex == b.vertex && a.halves == b.halves;
}

class StageGridBuilder
{
public:
    StageGridBuilder(const Input & in, const CyclePlan & plan, std::vector<GNode> & nodes, std::string & why) :
        in_(in), plan_(plan), nodes_(nodes), why_(why)
    {
        for(std::size_t k = 0; k < in.rawVertices.size(); ++k)
            cellIndex_[in.rawVertices[k].id] = static_cast<int>(k);
    }

    bool run(int & root)
    {
        nodes_.clear();
        root = -1;
        const std::size_t m = plan_.stages.size();
        if(m == 0)
            return fail("no stage");
        std::vector<Part> parts(m);
        for(std::size_t s = 0; s < m; ++s)
        {
            const Stage & st = plan_.stages[s];
            if(st.rankFrom < 0 || st.rankTo > in_.lastRank || st.rankTo <= st.rankFrom)
                return fail("a stage does not live between two frames");
            if((s == 0 && st.rankFrom != 0) || (s > 0 && st.rankFrom != plan_.stages[s - 1].rankTo) ||
               (s + 1 == m && st.rankTo != in_.lastRank))
                return fail("the stages do not follow each other from the first frame to the last one");
            if(!buildStage(st, parts[s]))
                return false;
        }
        for(std::size_t s = 0; s + 1 < m; ++s)
        {
            if(!joint(plan_.stages[s], plan_.stages[s + 1], parts[s], parts[s + 1]))
                return false;
        }
        for(std::size_t k = 0; k < nodes_.size(); ++k)
        {
            if(nodes_[k].previous < 0 || nodes_[k].next < 0)
                return fail("a node has no neighbour");
        }
        root = (parts[0].kind == Stage::RingStage) ? parts[0].firstItems[0] : parts[0].single;
        return true;
    }

private:
    const Input & in_;
    const CyclePlan & plan_;
    std::vector<GNode> & nodes_;
    std::string & why_;
    std::map<int,int> cellIndex_;

    struct Part
    {
        Stage::Kind kind;
        std::vector<int> firstItems, firstJoints, lastItems, lastJoints;   // ring: the nodes of the first and last rings
        int single;                                                        // closed edge, vertex: its node
        Part() : kind(Stage::RingStage), single(-1) {}
    };

    bool fail(const char * why)
    {
        why_ = why;
        return false;
    }

    int add(GNode::Kind kind, int ref, bool side, int rank)
    {
        GNode n;
        n.kind = kind;
        n.ref = ref;
        n.side = side;
        n.rank = rank;
        nodes_.push_back(n);
        return static_cast<int>(nodes_.size()) - 1;
    }

    const VertexLink * cellInfo(int id) const
    {
        const std::map<int,int>::const_iterator it = cellIndex_.find(id);
        return it == cellIndex_.end() ? 0 : &in_.rawVertices[static_cast<std::size_t>(it->second)];
    }

    bool buildStage(const Stage & st, Part & part)
    {
        part.kind = st.kind;
        if(st.kind == Stage::ClosedStage)
        {
            if(st.cell < 0 || st.cell >= static_cast<int>(in_.rawClosed.size()))
                return fail("bad closed edge");
            const ClosedEdge & c = in_.rawClosed[static_cast<std::size_t>(st.cell)];
            if(c.nearRank != st.rankFrom || c.farRank != st.rankTo)
                return fail("a closed edge does not live as long as its stage");
            part.single = add(GNode::ClosedCell, st.cell, st.side, -1);
            nodes_[static_cast<std::size_t>(part.single)].previous = part.single;
            nodes_[static_cast<std::size_t>(part.single)].next = part.single;
            return true;
        }
        if(st.kind == Stage::VertexStage)
        {
            const VertexLink * v = (st.cell >= 0 && st.cell < static_cast<int>(in_.rawVertices.size())) ?
                        &in_.rawVertices[static_cast<std::size_t>(st.cell)] : 0;
            if(!v || v->nearRank != st.rankFrom || v->farRank != st.rankTo)
                return fail("a vertex does not live as long as its stage");
            part.single = add(GNode::VertexCell, v->id, true, -1);
            nodes_[static_cast<std::size_t>(part.single)].previous = part.single;
            nodes_[static_cast<std::size_t>(part.single)].next = part.single;
            return true;
        }

        // A ring stage: the nodes of the layers, made on the data which goes from a frame to the other one
        if(st.layers.empty() || st.layers.size() != static_cast<std::size_t>(st.rankTo - st.rankFrom) ||
           st.shifts.size() != st.layers.size())
            return fail("a ring stage does not have a ring for each layer");
        for(std::size_t k = 0; k < st.edgeMap.size(); ++k)
        {
            if(st.edgeMap[k] < 0 || st.edgeMap[k] >= static_cast<int>(in_.rawEdges.size()))
                return fail("bad edge");
        }
        const Input sub = stageSubInput(in_, st.rankFrom, st.rankTo, st.edgeMap);
        CyclePlan sp;
        sp.kind = CyclePlan::LayeredRing;
        sp.layers = st.layers;
        sp.shifts = st.shifts;
        std::vector<GNode> sn;
        int sroot = -1;
        LayerGridBuilder builder(sub, sp, sn, why_);
        if(!builder.run(sroot))
            return false;
        const int base = static_cast<int>(nodes_.size());
        for(std::size_t k = 0; k < sn.size(); ++k)
        {
            GNode g = sn[k];
            if(g.kind == GNode::EdgeCell)
            {
                if(g.ref < 0 || g.ref >= static_cast<int>(st.edgeMap.size()))
                    return fail("bad edge");
                g.ref = st.edgeMap[static_cast<std::size_t>(g.ref)];
            }
            if(g.kind == GNode::KeyEdge || g.kind == GNode::KeyVertex)
                g.rank += st.rankFrom;
            if(g.previous >= 0) g.previous += base;
            if(g.next >= 0) g.next += base;
            if(g.before >= 0) g.before += base;
            if(g.after >= 0) g.after += base;
            nodes_.push_back(g);
        }
        part.firstItems = shifted(builder.firstItems(), base);
        part.firstJoints = shifted(builder.firstJoints(), base);
        part.lastItems = shifted(builder.lastItems(), base);
        part.lastJoints = shifted(builder.lastJoints(), base);
        if(part.firstItems.empty() || part.lastItems.empty())
            return fail("empty ring");
        return true;
    }

    static std::vector<int> shifted(const std::vector<int> & v, int base)
    {
        std::vector<int> r(v);
        for(std::size_t k = 0; k < r.size(); ++k)
            r[k] += base;
        return r;
    }

    const OpenEdge & stageEdge(const Stage & st, const Step & s) const
    {
        return in_.rawEdges[static_cast<std::size_t>(st.edgeMap[static_cast<std::size_t>(s.edge)])];
    }

    // The frame between two stages
    bool joint(const Stage & sa, const Stage & sb, const Part & A, const Part & B)
    {
        const Cyc & K = sa.to;
        const int rank = sa.rankTo;
        if(sb.rankFrom != rank || !stageEqual(K, sb.from))
            return fail("two stages do not meet on the same key cycle");

        if(K.kind == VertexCycle)
        {
            const int kv = add(GNode::KeyVertex, K.vertex, true, rank);
            nodes_[static_cast<std::size_t>(kv)].vsrc = 3;
            nodes_[static_cast<std::size_t>(kv)].previous = kv;
            nodes_[static_cast<std::size_t>(kv)].next = kv;
            if(A.kind == Stage::RingStage)
            {
                for(std::size_t k = 0; k < A.lastItems.size(); ++k)
                    nodes_[static_cast<std::size_t>(A.lastItems[k])].after = kv;
                for(std::size_t k = 0; k < A.lastJoints.size(); ++k)
                    nodes_[static_cast<std::size_t>(A.lastJoints[k])].after = kv;
                nodes_[static_cast<std::size_t>(kv)].before = A.lastItems[0];
            }
            else
            {
                nodes_[static_cast<std::size_t>(A.single)].after = kv;
                nodes_[static_cast<std::size_t>(kv)].before = A.single;
            }
            if(B.kind == Stage::RingStage)
            {
                for(std::size_t k = 0; k < B.firstItems.size(); ++k)
                    nodes_[static_cast<std::size_t>(B.firstItems[k])].before = kv;
                for(std::size_t k = 0; k < B.firstJoints.size(); ++k)
                    nodes_[static_cast<std::size_t>(B.firstJoints[k])].before = kv;
                nodes_[static_cast<std::size_t>(kv)].after = B.firstItems[0];
            }
            else
            {
                nodes_[static_cast<std::size_t>(B.single)].before = kv;
                nodes_[static_cast<std::size_t>(kv)].after = B.single;
            }
            return true;
        }

        if(K.kind == ClosedEdgeCycle)
        {
            if(A.kind != Stage::ClosedStage || B.kind != Stage::ClosedStage || K.halves.size() != 1)
                return fail("a closed key edge can only be between two inbetween closed edges");
            const int kc = add(GNode::KeyClosedEdge, K.halves[0].edge, K.halves[0].side, rank);
            nodes_[static_cast<std::size_t>(kc)].previous = kc;
            nodes_[static_cast<std::size_t>(kc)].next = kc;
            nodes_[static_cast<std::size_t>(A.single)].after = kc;
            nodes_[static_cast<std::size_t>(kc)].before = A.single;
            nodes_[static_cast<std::size_t>(B.single)].before = kc;
            nodes_[static_cast<std::size_t>(kc)].after = B.single;
            return true;
        }

        // A ring of key edges
        if(K.kind != EdgeListCycle || K.halves.empty())
            return fail("bad key cycle");
        if(A.kind == Stage::VertexStage || B.kind == Stage::VertexStage ||
           (A.kind == Stage::RingStage && B.kind == Stage::RingStage))
            return fail("a ring of key edges cannot be between these stages");
        const int N = static_cast<int>(K.halves.size());
        std::vector<int> tok(static_cast<std::size_t>(N)), kv(static_cast<std::size_t>(N));
        for(int u = 0; u < N; ++u)
        {
            const Half & h = K.halves[static_cast<std::size_t>(u)];
            kv[static_cast<std::size_t>(u)] = add(GNode::KeyVertex, h.edge, h.side, rank);
            nodes_[static_cast<std::size_t>(kv[static_cast<std::size_t>(u)])].vsrc = 1;
            tok[static_cast<std::size_t>(u)] = add(GNode::KeyEdge, h.edge, h.side, rank);
        }
        for(int u = 0; u < N; ++u)
        {
            GNode & v = nodes_[static_cast<std::size_t>(kv[static_cast<std::size_t>(u)])];
            v.previous = tok[static_cast<std::size_t>((u + N - 1) % N)];
            v.next = tok[static_cast<std::size_t>(u)];
            GNode & t = nodes_[static_cast<std::size_t>(tok[static_cast<std::size_t>(u)])];
            t.previous = kv[static_cast<std::size_t>(u)];
            t.next = kv[static_cast<std::size_t>((u + 1) % N)];
        }
        if(A.kind == Stage::RingStage)
        {
            if(!ringToTokens(sa, A, rank, K, tok, kv))
                return false;
        }
        else
        {
            for(int u = 0; u < N; ++u)
            {
                nodes_[static_cast<std::size_t>(tok[static_cast<std::size_t>(u)])].before = A.single;
                nodes_[static_cast<std::size_t>(kv[static_cast<std::size_t>(u)])].before = A.single;
            }
            nodes_[static_cast<std::size_t>(A.single)].after = tok[0];
        }
        if(B.kind == Stage::RingStage)
        {
            if(!tokensToRing(sb, B, rank, K, tok, kv))
                return false;
        }
        else
        {
            for(int u = 0; u < N; ++u)
            {
                nodes_[static_cast<std::size_t>(tok[static_cast<std::size_t>(u)])].after = B.single;
                nodes_[static_cast<std::size_t>(kv[static_cast<std::size_t>(u)])].after = B.single;
            }
            nodes_[static_cast<std::size_t>(B.single)].before = tok[static_cast<std::size_t>(N - 1)];
        }
        return true;
    }

    // The last ring of a ring stage ends on the key edges of K (as in LayerGridBuilder::transition(), where all
    // the edges of the ring end)
    bool ringToTokens(const Stage & sa, const Part & A, int rank, const Cyc & K,
                      const std::vector<int> & tok, const std::vector<int> & kv)
    {
        const std::vector<Step> & last = sa.layers.back();
        const int nA = static_cast<int>(last.size());
        if(nA != static_cast<int>(A.lastItems.size()) || nA != static_cast<int>(A.lastJoints.size()))
            return fail("bad ring");
        std::vector<Half> U;
        std::vector<int> aItem, firstUnit(static_cast<std::size_t>(nA), -1);
        for(int k = 0; k < nA; ++k)
        {
            const OpenEdge & e = stageEdge(sa, last[static_cast<std::size_t>(k)]);
            const std::vector<Half> after = orientedAfter(e, last[static_cast<std::size_t>(k)].side);
            if(e.farRank != rank || after.empty())
                return fail("an edge of the last ring does not end on key edges");
            firstUnit[static_cast<std::size_t>(k)] = static_cast<int>(U.size());
            for(std::size_t q = 0; q < after.size(); ++q)
            {
                U.push_back(after[q]);
                aItem.push_back(k);
            }
            const VertexLink * info = cellInfo(nodes_[static_cast<std::size_t>(A.lastJoints[static_cast<std::size_t>(k)])].ref);
            if(!info || info->farRank != rank)
                return fail("a vertex goes on living at a frame at which the boundary is made of key cells");
        }
        if(U.size() != K.halves.size())
            return fail("the last ring does not end on the key cycle");
        for(std::size_t u = 0; u < U.size(); ++u)
        {
            if(!(U[u] == K.halves[u]))
                return fail("the last ring does not end on the key cycle");
        }
        for(std::size_t u = 0; u < U.size(); ++u)
        {
            const int k = aItem[u];
            const int item = A.lastItems[static_cast<std::size_t>(k)];
            nodes_[static_cast<std::size_t>(tok[u])].before = item;
            if(static_cast<int>(u) == firstUnit[static_cast<std::size_t>(k)])
            {
                const int j = A.lastJoints[static_cast<std::size_t>(k)];
                nodes_[static_cast<std::size_t>(kv[u])].before = j;
                nodes_[static_cast<std::size_t>(j)].after = kv[u];
            }
            else
            {
                nodes_[static_cast<std::size_t>(kv[u])].before = item;
            }
        }
        for(int k = 0; k < nA; ++k)
            nodes_[static_cast<std::size_t>(A.lastItems[static_cast<std::size_t>(k)])].after =
                    tok[static_cast<std::size_t>(firstUnit[static_cast<std::size_t>(k)])];
        return true;
    }

    // The first ring of a ring stage starts on the key edges of K (as in LayerGridBuilder::transition(), where all
    // the edges of the ring start)
    bool tokensToRing(const Stage & sb, const Part & B, int rank, const Cyc & K,
                      const std::vector<int> & tok, const std::vector<int> & kv)
    {
        const std::vector<Step> & first = sb.layers[0];
        const int nB = static_cast<int>(first.size());
        const int N = static_cast<int>(K.halves.size());
        if(nB != static_cast<int>(B.firstItems.size()) || nB != static_cast<int>(B.firstJoints.size()))
            return fail("bad ring");
        std::vector<Half> seq;
        std::vector<int> posEdge, start(static_cast<std::size_t>(nB), -1), len(static_cast<std::size_t>(nB), 0);
        for(int f = 0; f < nB; ++f)
        {
            const OpenEdge & e = stageEdge(sb, first[static_cast<std::size_t>(f)]);
            const std::vector<Half> before = orientedBefore(e, first[static_cast<std::size_t>(f)].side);
            if(e.nearRank != rank || before.empty())
                return fail("an edge of the first ring does not start on key edges");
            start[static_cast<std::size_t>(f)] = static_cast<int>(seq.size());
            len[static_cast<std::size_t>(f)] = static_cast<int>(before.size());
            for(std::size_t q = 0; q < before.size(); ++q)
            {
                seq.push_back(before[q]);
                posEdge.push_back(f);
            }
            const VertexLink * info = cellInfo(nodes_[static_cast<std::size_t>(B.firstJoints[static_cast<std::size_t>(f)])].ref);
            if(!info || info->nearRank != rank)
                return fail("a vertex does not start at the frame at which the boundary is made of key cells");
        }
        if(static_cast<int>(seq.size()) != N)
            return fail("the first ring does not start on the key cycle");
        // the ring lists the key edges from some starting point: token u is the position (u + rho) of the ring
        int rho = -1;
        for(int r = 0; r < N && rho < 0; ++r)
        {
            bool same = true;
            for(int u = 0; u < N && same; ++u)
                same = (seq[static_cast<std::size_t>((u + r) % N)] == K.halves[static_cast<std::size_t>(u)]);
            if(same)
                rho = r;
        }
        if(rho < 0)
            return fail("the first ring does not start on the key cycle");
        for(int u = 0; u < N; ++u)
        {
            const int q = (u + rho) % N;
            const int f = posEdge[static_cast<std::size_t>(q)];
            nodes_[static_cast<std::size_t>(tok[static_cast<std::size_t>(u)])].after = B.firstItems[static_cast<std::size_t>(f)];
            if(q == start[static_cast<std::size_t>(f)])
            {
                const int j = B.firstJoints[static_cast<std::size_t>(f)];
                nodes_[static_cast<std::size_t>(kv[static_cast<std::size_t>(u)])].after = j;
                nodes_[static_cast<std::size_t>(j)].before = kv[static_cast<std::size_t>(u)];
            }
            else
            {
                nodes_[static_cast<std::size_t>(kv[static_cast<std::size_t>(u)])].after = B.firstItems[static_cast<std::size_t>(f)];
            }
        }
        for(int f = 0; f < nB; ++f)
        {
            const int lastQ = (start[static_cast<std::size_t>(f)] + len[static_cast<std::size_t>(f)] - 1) % N;
            const int u = ((lastQ - rho) % N + N) % N;
            nodes_[static_cast<std::size_t>(B.firstItems[static_cast<std::size_t>(f)])].before = tok[static_cast<std::size_t>(u)];
        }
        return true;
    }
};

} // namespace detail

// Build the nodes for the plan (kind StagedCycle). The result is checked (validateLayerGrid()), as for a layered
// ring.
inline bool buildStagedGrid(const Input & in, const CyclePlan & plan, std::vector<GNode> & nodes, int & root,
                            std::string & why)
{
    detail::StageGridBuilder builder(in, plan, nodes, why);
    if(!builder.run(root))
    {
        nodes.clear();
        root = -1;
        return false;
    }
    if(!validateLayerGrid(in, nodes, root, why))
    {
        nodes.clear();
        root = -1;
        return false;
    }
    return true;
}

// ------------------- The boundary of several cells (split, merge, collapse) -------------------
//
// A face which splits into several faces at a frame (or several faces which merge into one), possibly with strokes
// (key edges), points (key vertices) and closed curves (key closed edges) which go along: the boundary of the cells of
// one frame is the boundary of their union. The faces never overlap, and they meet along edges and at vertices (like
// two disks which touch at a point, or the pieces of a chain of lenses), so, for each connected part of the union, it is
// a single closed walk of the key edges, which goes through a vertex once for each face (or stroke) which has it. An
// edge shared by two faces is not on the boundary of the union, so it is not in the walk; a stroke, which has no
// area, is gone along in both directions. The inbetween face goes from the cycles of the cells of the first frame to
// the cycles of the cells of the second one, as it goes from the cycle of a face to the cycle of another.
//
// The walk is the boundary of the outside of the planar graph made by the cycles: the cycles are all oriented in the
// same direction, and at each vertex the walk goes on by the first edge which is met when turning around the vertex,
// from the edge it comes by. Which turn is the one which stays outside of the faces depends on the orientation of the
// plane, so both turns are tried. The directions of the edges at a vertex are those of their tangents, which are not
// reliable when two edges leave a vertex in nearly the same direction, or cross each other close to it (this
// happens in drawings): when no turn gives a walk which goes along everything once, the walk is searched without
// trusting the angles (it is an Euler circuit of the halfedges, found by backtracking, trying the edges in the order of
// the angles). When the parts of the union touch at vertices, as the lenses of a chain do, the walk is then the only one
// there is.

// A halfedge of a cycle, with the directions in which it leaves its two vertices (angles in radians, as atan2)
struct GeoHalf
{
    Half h;
    int startVertex;      // id of the key vertex where it starts (-1: a closed edge, with no vertex)
    int endVertex;
    double startAngle;    // direction in which it leaves its start vertex
    double endAngle;      // direction in which it leaves its end vertex, going back along itself
    GeoHalf() : startVertex(-1), endVertex(-1), startAngle(0), endAngle(0) {}
};

// A cycle of the boundary of a face, or an edge, with its signed area (its sign tells the direction of the halfedges)
struct GeoLobe
{
    std::vector<GeoHalf> halves;
    double area;          // signed area enclosed by the halfedges, as they are
    bool stroke;          // a stroke: edges with no area, gone along forth and back (its halfedges make a closed walk)
    bool hole;            // a hole of a face: the walk goes around it the other way than around the face
    GeoLobe() : area(0), stroke(false), hole(false) {}
};

namespace detail
{

inline GeoHalf geoFlipped(const GeoHalf & g)
{
    GeoHalf r;
    r.h = flipped(g.h);
    r.startVertex = g.endVertex;
    r.endVertex = g.startVertex;
    r.startAngle = g.endAngle;
    r.endAngle = g.startAngle;
    return r;
}

// The angle to turn from the direction `from` to the direction `to`, turning in the direction `rule` (1: positive
// angles, -1: negative angles), in ]0, 2 pi]: the same direction is a whole turn (the last one to be met)
inline double geoTurn(double from, double to, int rule)
{
    const double twoPi = 6.283185307179586;
    double d = (to - from) * rule;
    while(d <= 1e-12)
        d += twoPi;
    while(d > twoPi + 1e-12)
        d -= twoPi;
    return d;
}

// The walk which starts with all[ids[0]], goes on at each vertex with the first halfedge met when turning in the
// direction `rule`, and comes back to its start; true if it goes along every halfedge of `ids` once.
inline bool geoTrace(const std::vector<GeoHalf> & all, const std::vector<std::size_t> & ids, int rule,
                     std::vector<GeoHalf> & walk)
{
    walk.clear();
    if(ids.empty())
        return false;
    std::vector<char> used(all.size(), 0);
    const std::size_t first = ids[0];
    std::size_t cur = first;
    for(;;)
    {
        walk.push_back(all[cur]);
        used[cur] = 1;
        const GeoHalf & c = all[cur];
        std::size_t best = all.size();
        double bestTurn = 1e30;
        for(std::size_t q = 0; q < ids.size(); ++q)
        {
            const std::size_t k = ids[q];
            if(all[k].startVertex != c.endVertex)
                continue;
            const double t = geoTurn(c.endAngle, all[k].startAngle, rule);
            if(t < bestTurn - 1e-12)
            {
                bestTurn = t;
                best = k;
            }
        }
        if(best == all.size())
            return false;
        if(best == first)
            break;
        if(used[best])
            return false;
        cur = best;
    }
    return walk.size() == ids.size();
}

// The walks of the boundaries of the regions around the halfedges `ids`: each halfedge is followed by the first
// halfedge met when turning in the direction `rule` at its end vertex, and the walks are the cycles of this
// succession. False if two halfedges have the same follower (the directions at a vertex do not fit together).
inline bool geoFaces(const std::vector<GeoHalf> & all, const std::vector<std::size_t> & ids, int rule,
                     std::vector< std::vector<GeoHalf> > & walks)
{
    walks.clear();
    const std::size_t n = ids.size();
    if(n == 0)
        return false;
    std::vector<std::size_t> next(n, n);
    std::vector<char> taken(n, 0);
    for(std::size_t i = 0; i < n; ++i)
    {
        const GeoHalf & c = all[ids[i]];
        std::size_t best = n;
        double bestTurn = 1e30;
        for(std::size_t j = 0; j < n; ++j)
        {
            if(all[ids[j]].startVertex != c.endVertex)
                continue;
            const double t = geoTurn(c.endAngle, all[ids[j]].startAngle, rule);
            if(t < bestTurn - 1e-12)
            {
                bestTurn = t;
                best = j;
            }
        }
        if(best == n || taken[best])
            return false;
        taken[best] = 1;
        next[i] = best;
    }
    std::vector<char> seen(n, 0);
    for(std::size_t i = 0; i < n; ++i)
    {
        if(seen[i])
            continue;
        std::vector<GeoHalf> walk;
        std::size_t cur = i;
        while(!seen[cur])
        {
            seen[cur] = 1;
            walk.push_back(all[ids[cur]]);
            cur = next[cur];
        }
        walks.push_back(walk);
    }
    return true;
}

// An Euler circuit of the halfedges `ids` (a closed walk which goes along each of them once), by backtracking: at each
// vertex the halfedges are tried in the order in which they are met when turning in the direction `rule`.
class GeoEuler
{
public:
    enum { kBudget = 200000 };

    GeoEuler(const std::vector<GeoHalf> & all, const std::vector<std::size_t> & ids, int rule) :
        all_(all), ids_(ids), succ_(ids.size()), used_(ids.size(), 0), budget_(kBudget)
    {
        for(std::size_t i = 0; i < ids_.size(); ++i)
        {
            const GeoHalf & c = all_[ids_[i]];
            std::vector< std::pair<double, std::size_t> > cand;
            for(std::size_t j = 0; j < ids_.size(); ++j)
            {
                if(all_[ids_[j]].startVertex == c.endVertex)
                    cand.push_back(std::make_pair(geoTurn(c.endAngle, all_[ids_[j]].startAngle, rule), j));
            }
            std::sort(cand.begin(), cand.end());
            for(std::size_t q = 0; q < cand.size(); ++q)
                succ_[i].push_back(cand[q].second);
        }
    }

    bool run(std::vector<GeoHalf> & walk)
    {
        walk.clear();
        if(ids_.empty())
            return false;
        path_.clear();
        path_.push_back(0);
        used_[0] = 1;
        if(!go(0))
            return false;
        for(std::size_t i = 0; i < path_.size(); ++i)
            walk.push_back(all_[ids_[path_[i]]]);
        return true;
    }

private:
    bool go(std::size_t cur)
    {
        if(path_.size() == ids_.size())
            return all_[ids_[cur]].endVertex == all_[ids_[0]].startVertex;
        if(budget_ <= 0)
            return false;
        --budget_;
        for(std::size_t q = 0; q < succ_[cur].size(); ++q)
        {
            const std::size_t s = succ_[cur][q];
            if(used_[s])
                continue;
            used_[s] = 1;
            path_.push_back(s);
            if(go(s))
                return true;
            path_.pop_back();
            used_[s] = 0;
        }
        return false;
    }

    const std::vector<GeoHalf> & all_;
    const std::vector<std::size_t> & ids_;
    std::vector< std::vector<std::size_t> > succ_;
    std::vector<char> used_;
    std::vector<std::size_t> path_;
    long budget_;
};

inline int geoRoot(std::map<int, int> & parent, int v)
{
    while(parent[v] != v)
    {
        parent[v] = parent[parent[v]];
        v = parent[v];
    }
    return v;
}

// The halfedges which are connected through vertices (a halfedge with no vertex, of a closed edge, is alone)
inline std::vector< std::vector<std::size_t> > geoParts(const std::vector<GeoHalf> & all)
{
    std::map<int, int> parent;
    for(std::size_t i = 0; i < all.size(); ++i)
    {
        if(all[i].startVertex < 0 || all[i].endVertex < 0)
            continue;
        if(!parent.count(all[i].startVertex))
            parent[all[i].startVertex] = all[i].startVertex;
        if(!parent.count(all[i].endVertex))
            parent[all[i].endVertex] = all[i].endVertex;
        const int a = geoRoot(parent, all[i].startVertex);
        const int b = geoRoot(parent, all[i].endVertex);
        if(a != b)
            parent[a] = b;
    }
    std::vector< std::vector<std::size_t> > parts;
    std::map<int, std::size_t> partOfRoot;
    for(std::size_t i = 0; i < all.size(); ++i)
    {
        if(all[i].startVertex < 0 || all[i].endVertex < 0)
        {
            parts.push_back(std::vector<std::size_t>(1, i));
            continue;
        }
        const int r = geoRoot(parent, all[i].startVertex);
        std::map<int, std::size_t>::iterator it = partOfRoot.find(r);
        if(it == partOfRoot.end())
        {
            partOfRoot[r] = parts.size();
            parts.push_back(std::vector<std::size_t>(1, i));
        }
        else
        {
            parts[it->second].push_back(i);
        }
    }
    return parts;
}

} // namespace detail

// The vertices where the cycles of two different faces do not fit together: the sector (on the left of the cycle)
// of a face at a vertex overlaps the sector of another face. The directions of the edges are those of their tangents,
// which tell the wrong order when two edges cross each other near their vertex (it happens in drawings).
inline std::set<int> geoInconsistentVertices(const std::vector< std::vector<GeoHalf> > & oriented,
                                             const std::vector<char> & stroke)
{
    const double twoPi = 6.283185307179586;
    struct Wedge { int vertex; std::size_t lobe; double start; double length; };
    std::vector<Wedge> wedges;
    for(std::size_t i = 0; i < oriented.size(); ++i)
    {
        if(stroke[i])
            continue;
        const std::vector<GeoHalf> & h = oriented[i];
        const std::size_t n = h.size();
        for(std::size_t k = 0; k < n; ++k)
        {
            const GeoHalf & a = h[(k + n - 1) % n];
            const GeoHalf & b = h[k];
            if(b.startVertex < 0)
                continue;
            double d = std::fmod(a.endAngle - b.startAngle, twoPi);
            if(d < 0)
                d += twoPi;
            if(d < 1e-9 || d > twoPi - 1e-9)
                continue;      // goes back along the same edge: a spike of the cycle, not a sector
            Wedge w;
            w.vertex = b.startVertex;
            w.lobe = i;
            w.start = b.startAngle;
            w.length = d;
            wedges.push_back(w);
        }
    }
    std::set<int> bad;
    for(std::size_t p = 0; p < wedges.size(); ++p)
    {
        for(std::size_t q = p + 1; q < wedges.size(); ++q)
        {
            if(wedges[p].vertex != wedges[q].vertex || wedges[p].lobe == wedges[q].lobe)
                continue;
            double ds = std::fmod(wedges[q].start - wedges[p].start, twoPi);
            if(ds < 0)
                ds += twoPi;
            double dp = std::fmod(wedges[p].start - wedges[q].start, twoPi);
            if(dp < 0)
                dp += twoPi;
            const double eps = 1e-7;
            const bool sameStart = (ds < eps || ds > twoPi - eps);
            const bool qInP = (ds > eps && ds < wedges[p].length - eps);
            const bool pInQ = (dp > eps && dp < wedges[q].length - eps);
            if(sameStart || qInP || pInQ)
                bad.insert(wedges[p].vertex);
        }
    }
    return bad;
}

// The walks along the boundary of the union of the cells whose cycles are `lobes`, as halfedges with their vertices,
// one for each boundary of a connected part of the union (the outside of a ring of faces and its hole are two walks;
// the faces of a chain which touch at vertices make one), each from any starting point. False if there is none: a
// cycle is not closed, or the cells cancel each other.
inline bool unionWalks(const std::vector<GeoLobe> & lobes, std::vector< std::vector<GeoHalf> > & walks)
{
    walks.clear();
    if(lobes.empty())
        return false;
    for(std::size_t i = 0; i < lobes.size(); ++i)
    {
        const std::vector<GeoHalf> & h = lobes[i].halves;
        if(h.empty())
            return false;
        if(h.size() == 1 && h[0].startVertex < 0 && h[0].endVertex < 0)
            continue;       // a closed edge
        for(std::size_t k = 0; k < h.size(); ++k)
        {
            if(h[k].startVertex < 0 || h[k].endVertex < 0 || h[k].endVertex != h[(k + 1) % h.size()].startVertex)
                return false;
        }
    }
    for(int dir = 0; dir < 2; ++dir)
    {
        // all the cycles in the same direction (the faces on the left, the holes on the right)
        std::vector< std::vector<GeoHalf> > oriented(lobes.size());
        std::vector<char> stroke(lobes.size(), 0);
        for(std::size_t i = 0; i < lobes.size(); ++i)
        {
            const std::vector<GeoHalf> & h = lobes[i].halves;
            stroke[i] = lobes[i].stroke ? 1 : 0;
            bool reverse = false;
            if(!lobes[i].stroke)
            {
                reverse = lobes[i].hole ? (lobes[i].area > 0) : (lobes[i].area < 0);
                if(dir == 1)
                    reverse = !reverse;
            }
            if(!reverse)
            {
                oriented[i] = h;
            }
            else
            {
                for(std::size_t k = h.size(); k > 0; --k)
                    oriented[i].push_back(detail::geoFlipped(h[k - 1]));
            }
        }
        const std::set<int> bad = geoInconsistentVertices(oriented, stroke);

        std::vector<GeoHalf> all;
        std::vector<std::size_t> owner;
        for(std::size_t i = 0; i < oriented.size(); ++i)
        {
            for(std::size_t k = 0; k < oriented[i].size(); ++k)
            {
                all.push_back(oriented[i][k]);
                owner.push_back(i);
            }
        }
        // an edge between two of the cells is gone along in both directions: it is not on the boundary of the union
        // (the two directions of a stroke, or of an antenna of a face, are not such a pair)
        std::size_t a = 0;
        while(a < all.size())
        {
            bool removed = false;
            for(std::size_t b = a + 1; b < all.size(); ++b)
            {
                if(owner[b] != owner[a] && all[b].h == flipped(all[a].h))
                {
                    all.erase(all.begin() + b);
                    owner.erase(owner.begin() + b);
                    all.erase(all.begin() + a);
                    owner.erase(owner.begin() + a);
                    removed = true;
                    break;
                }
            }
            if(!removed)
                ++a;
        }
        if(all.empty())
            return false;

        const std::vector< std::vector<std::size_t> > parts = detail::geoParts(all);
        std::vector< std::vector<GeoHalf> > result;
        bool ok = true;
        for(std::size_t p = 0; p < parts.size() && ok; ++p)
        {
            // Do the directions of the edges at the vertices of this part fit together?
            bool reliable = true;
            for(std::size_t q = 0; q < parts[p].size() && reliable; ++q)
            {
                if(bad.count(all[parts[p][q]].startVertex))
                    reliable = false;
            }
            bool found = false;
            if(reliable)
            {
                // the turn which gives the fewest walks is the one which goes around the outside of the faces (the
                // other one goes around each face on its own)
                std::vector< std::vector<GeoHalf> > best;
                for(int rule = -1; rule <= 1; rule += 2)
                {
                    std::vector< std::vector<GeoHalf> > w;
                    if(detail::geoFaces(all, parts[p], rule, w) && (!found || w.size() < best.size()))
                    {
                        best = w;
                        found = true;
                    }
                }
                if(found)
                    result.insert(result.end(), best.begin(), best.end());
            }
            // Otherwise a single walk along everything of the part
            for(int rule = -1; rule <= 1 && !found; rule += 2)
            {
                std::vector<GeoHalf> w;
                detail::GeoEuler euler(all, parts[p], rule);
                if(euler.run(w))
                {
                    result.push_back(w);
                    found = true;
                }
            }
            if(!found)
                ok = false;
        }
        if(ok)
        {
            walks = result;
            return true;
        }
    }
    return false;
}

// The same when the cells make a single walk: false if there are several, or none
inline bool unionWalk(const std::vector<GeoLobe> & lobes, std::vector<GeoHalf> & walk)
{
    walk.clear();
    std::vector< std::vector<GeoHalf> > walks;
    if(lobes.size() < 2 || !unionWalks(lobes, walks) || walks.size() != 1)
        return false;
    walk = walks[0];
    return true;
}

} // namespace IFExt
} // namespace VectorAnimationComplex

namespace VectorAnimationComplex
{
namespace IFExt
{

struct Failure
{
    enum Reason
    {
        Success,
        CycleCountMismatch,   // the two faces don't have the same number of cycles
        MissingInbetween,     // some key edge (or key vertex) of face 1 isn't in any inbetween cell
        Inconsistent          // inbetween cells exist, but they don't form a loop ending exactly on a cycle of face 2
    };

    Reason reason;
    int cycle1;     // index of the problematic cycle of face 1 (-1 if not applicable)
    int cell;       // MissingInbetween: id of the key edge/vertex not covered
    bool isVertex;  // MissingInbetween: whether 'cell' is a vertex

    Failure() : reason(Success), cycle1(-1), cell(-1), isVertex(false) {}
};

struct Result
{
    bool ok;
    std::vector<CyclePlan> plans;   // one per cycle of face 1, same order
    Failure failure;

    Result() : ok(false) {}
};


// ------------------------------- Implementation ----------------------------

namespace detail
{

// Is 'a' equal to 'b' up to a circular shift?
inline bool isRotationOf(const std::vector<Half> & a, const std::vector<Half> & b)
{
    if(a.size() != b.size())
        return false;
    const std::size_t n = a.size();
    if(n == 0)
        return true;
    for(std::size_t r = 0; r < n; ++r)
    {
        bool ok = true;
        for(std::size_t i = 0; i < n; ++i)
        {
            if(!(a[i] == b[(i + r) % n]))
            {
                ok = false;
                break;
            }
        }
        if(ok)
            return true;
    }
    return false;
}

// Do the two cycles contain the same key cells, in the same circular order,
// whichever the direction in which they are traversed?
inline bool sameCycleEitherDirection(const Cyc & a, const Cyc & b)
{
    if(a.kind != b.kind)
        return false;

    switch(a.kind)
    {
    case VertexCycle:
        return a.vertex == b.vertex;
    case ClosedEdgeCycle:
        return a.halves.size() == 1 && b.halves.size() == 1 &&
               a.halves[0].edge == b.halves[0].edge;
    case EdgeListCycle:
        return isRotationOf(a.halves, b.halves) ||
               isRotationOf(a.halves, reversedHalves(b.halves));
    }
    return false;
}

// Does the before-cycle of a closed inbetween edge describe the same loop as c1?
// If yes, 'side' tells whether c1 is traversed in the same direction.
inline bool matchClosedBefore(const Cyc & c1, const Cyc & ieBefore, bool & side)
{
    if(c1.kind != ieBefore.kind)
        return false;

    switch(c1.kind)
    {
    case VertexCycle:
        side = true;
        return c1.vertex == ieBefore.vertex;
    case ClosedEdgeCycle:
        if(c1.halves.size() != 1 || ieBefore.halves.size() != 1)
            return false;
        if(c1.halves[0].edge != ieBefore.halves[0].edge)
            return false;
        side = (c1.halves[0].side == ieBefore.halves[0].side);
        return true;
    case EdgeListCycle:
        if(isRotationOf(c1.halves, ieBefore.halves))
        {
            side = true;
            return true;
        }
        if(isRotationOf(c1.halves, reversedHalves(ieBefore.halves)))
        {
            side = false;
            return true;
        }
        return false;
    }
    return false;
}

// A ring of halfedges where a halfedge is followed by the same halfedge in the other direction (along an edge
// and straight back: an "antenna", or "spike") is the same loop as the ring without them. This removes all of
// them, also across the end of the list (the ring is circular).
inline std::vector<Half> reducedCyclic(const std::vector<Half> & v)
{
    std::vector<Half> r;
    r.reserve(v.size());
    for(std::size_t i = 0; i < v.size(); ++i)
    {
        if(!r.empty() && r.back() == flipped(v[i]))
            r.pop_back();
        else
            r.push_back(v[i]);
    }
    std::size_t lo = 0;
    std::size_t hi = r.size();
    while(hi >= lo + 2 && r[lo] == flipped(r[hi - 1]))
    {
        ++lo;
        --hi;
    }
    return std::vector<Half>(r.begin() + lo, r.begin() + hi);
}

// Depth-first search of a ring of inbetween open edges going all the way around
// c1 (in either direction, starting at any junction), such that the boundary
// of the ring at t2 is c2.
class RingSearch
{
public:
    RingSearch(const Input & in, const Cyc & c1, const Cyc & c2) :
        in_(in), c1_(c1), c2_(c2), n_(0), rot_(0), budget_(0)
    {
        if(c1.kind == EdgeListCycle)
            n_ = static_cast<int>(c1.halves.size());
        if(c2.kind == EdgeListCycle)
            reduced2_ = reducedCyclic(c2.halves);
    }

    bool run(std::vector<Step> & outSteps)
    {
        if(c1_.kind == ClosedEdgeCycle)
            return false;
        if(c1_.kind == EdgeListCycle && (n_ == 0 || c1_.startVertices.size() != c1_.halves.size()))
            return false;

        // A ring can start anywhere: try all circular shifts of c1.
        const int numShifts = (c1_.kind == VertexCycle) ? 1 : n_;
        for(rot_ = 0; rot_ < numShifts; ++rot_)
        {
            steps_.clear();
            if(dfs(0, VertexChain(), false, VertexChain(), std::vector<int>()))
            {
                outSteps = steps_;
                return true;
            }
        }

        // Nothing matches exactly. Perhaps some inbetween edges start from key edges which are not on c1 and
        // come straight back along them (an "antenna": a stem of the shape at t1 which is not part of the face
        // there, e.g. a shape which opens like a mouth): see dfsSpurs().
        if(c1_.kind == EdgeListCycle && hasForeignEdges())
        {
            degree_.clear();
            for(std::size_t k = 0; k < in_.openEdges.size(); ++k)
            {
                ++degree_[in_.openEdges[k].start];
                ++degree_[in_.openEdges[k].end];
            }
            budget_ = kSpurBudget;
            for(rot_ = 0; rot_ < numShifts && budget_ >= 0; ++rot_)
            {
                steps_.clear();
                usedDir_.assign(in_.openEdges.size() * 2, 0);
                if(dfsSpurs(0, std::vector<Half>(), VertexChain(), false, VertexChain(), std::vector<int>(), -1))
                {
                    outSteps = steps_;
                    return true;
                }
            }
        }
        return false;
    }

private:
    enum { kMaxSpur = 8, kSpurBudget = 200000 };

    const Input & in_;
    const Cyc & c1_;
    const Cyc & c2_;
    int n_;
    int rot_;
    std::vector<Step> steps_;
    std::vector<Half> reduced2_;                 // c2 without its antennas
    int budget_;                                 // calls of dfsSpurs() left
    std::vector<char> usedDir_;                  // inbetween edges already traversed, per direction
    std::map<VertexChain, int> degree_;          // number of edge ends at each animated vertex

    const Half & half(int pos) const
    {
        return c1_.halves[(pos + rot_) % n_];
    }

    // Key vertex of c1 at the junction located before halves[pos]
    // (pos == n_ is the same junction as pos == 0).
    int junction(int pos) const
    {
        if(c1_.kind == VertexCycle)
            return c1_.vertex;
        return c1_.startVertices[((pos % n_) + rot_) % n_];
    }

    bool matchesAt(int pos, const OpenEdge & ie, bool side) const
    {
        const int len = static_cast<int>(ie.before.size());
        for(int j = 0; j < len; ++j)
        {
            const Half & h = half(pos + j);
            if(side)
            {
                if(!(h == ie.before[j]))
                    return false;
            }
            else
            {
                if(!(h == flipped(ie.before[len - 1 - j])))
                    return false;
            }
        }
        return true;
    }

    // Is the boundary at t2 of the current ring equal to c2?
    bool afterMatches() const
    {
        std::vector<Half> s2;
        for(std::size_t i = 0; i < steps_.size(); ++i)
        {
            const OpenEdge & ie = in_.openEdges[steps_[i].edge];
            if(steps_[i].side)
            {
                s2.insert(s2.end(), ie.after.begin(), ie.after.end());
            }
            else
            {
                std::vector<Half> r = reversedHalves(ie.after);
                s2.insert(s2.end(), r.begin(), r.end());
            }
        }

        if(c2_.kind == VertexCycle)
        {
            if(!s2.empty())
                return false;
            for(std::size_t i = 0; i < steps_.size(); ++i)
            {
                if(in_.openEdges[steps_[i].edge].afterVertex != c2_.vertex)
                    return false;
            }
            return true;
        }
        else if(c2_.kind == EdgeListCycle)
        {
            if(s2.empty())
                return false;
            if(isRotationOf(s2, c2_.halves) || isRotationOf(s2, reversedHalves(c2_.halves)))
                return true;
            // The ring may end on c2 plus antennas: the edges which go along a key edge on one side of a stem
            // and come back on the other side (the stem of a shape which closes up into a line at t2) are not
            // part of the boundary of the face there, they have no area. The ring is the same loop without them.
            const std::vector<Half> r2 = reducedCyclic(s2);
            if(r2.empty())
                return false;
            return isRotationOf(r2, reduced2_) || isRotationOf(r2, reversedHalves(reduced2_));
        }
        return false;
    }

    // Does an inbetween edge start from a key edge which is not on c1?
    bool hasForeignEdges() const
    {
        std::set<int> own;
        for(std::size_t i = 0; i < c1_.halves.size(); ++i)
            own.insert(c1_.halves[i].edge);
        for(std::size_t k = 0; k < in_.openEdges.size(); ++k)
        {
            const std::vector<Half> & b = in_.openEdges[k].before;
            for(std::size_t j = 0; j < b.size(); ++j)
            {
                if(own.find(b[j].edge) == own.end())
                    return true;
            }
        }
        return false;
    }

    // Same search as dfs(), but the ring may also go along key edges which are not on c1 and come straight
    // back along them (the walk of the ring at t1 is c1 plus antennas, as the walk at t2 is c2 plus antennas).
    //
    // The walk at t1 is kept as the part which has been matched with c1 (pos halfedges of c1, as in dfs()) and
    // `spur`, what is beyond it: the halfedges gone along since the last point where the walk was on c1.
    // A halfedge which does not go on along c1 is pushed on the spur, and the same halfedge in the other
    // direction takes it off: the ring has to end with an empty spur, all of c1 matched.
    //
    // The ring never goes along an inbetween edge twice in the same direction, and goes straight back along the
    // edge it has just left only where nothing else is attached to the vertex (a stroke which ends there).
    bool dfsSpurs(int pos, const std::vector<Half> & spur, const VertexChain & cur, bool haveFirst,
                  const VertexChain & first, const std::vector<int> & zeroUsed, int lastDir)
    {
        if(--budget_ < 0)
            return false;
        if(haveFirst && pos == n_ && spur.empty() && cur == first && !steps_.empty() && afterMatches())
            return true;

        for(std::size_t k = 0; k < in_.openEdges.size(); ++k)
        {
            const OpenEdge & ie = in_.openEdges[k];

            for(int s = 0; s < 2; ++s)
            {
                const bool side = (s == 0);
                const int dir = static_cast<int>(k) * 2 + s;
                if(usedDir_[dir])
                    continue;
                const VertexChain & startAV = side ? ie.start : ie.end;
                const VertexChain & endAV   = side ? ie.end : ie.start;

                if(haveFirst && !(startAV == cur))
                    continue;
                if(lastDir >= 0 && (lastDir >> 1) == static_cast<int>(k))
                {
                    // straight back: only at the end of a stroke
                    const std::map<VertexChain, int>::const_iterator d = degree_.find(cur);
                    if(d == degree_.end() || d->second != 1)
                        continue;
                }

                const int len = static_cast<int>(ie.before.size());
                int p = pos;
                std::vector<Half> sp = spur;
                std::vector<int> nextZeroUsed;
                if(len == 0)
                {
                    // grows from a key vertex of t1: on c1 if the walk is on c1, anywhere at the end of a spur
                    if(sp.empty() && ie.beforeVertex != junction(pos))
                        continue;
                    if(std::find(zeroUsed.begin(), zeroUsed.end(), dir) != zeroUsed.end())
                        continue;
                    nextZeroUsed = zeroUsed;
                    nextZeroUsed.push_back(dir);
                }
                else
                {
                    bool tooLong = false;
                    for(int j = 0; j < len && !tooLong; ++j)
                    {
                        const Half x = side ? ie.before[j] : flipped(ie.before[len - 1 - j]);
                        if(!sp.empty())
                        {
                            if(sp.back() == flipped(x))
                                sp.pop_back();
                            else if(static_cast<int>(sp.size()) >= static_cast<int>(kMaxSpur))
                                tooLong = true;
                            else
                                sp.push_back(x);
                        }
                        else if(p < n_ && x == half(p))
                            ++p;
                        else if(p > 0 && x == flipped(half(p - 1)))
                            --p;
                        else
                            sp.push_back(x);
                    }
                    if(tooLong)
                        continue;
                }

                usedDir_[dir] = 1;
                steps_.push_back(Step(static_cast<int>(k), side));
                if(dfsSpurs(p, sp, endAV, true, haveFirst ? first : startAV, nextZeroUsed, dir))
                    return true;
                steps_.pop_back();
                usedDir_[dir] = 0;
                if(budget_ < 0)
                    return false;
            }
        }
        return false;
    }

    // pos:      number of halfedges of c1 covered so far
    // cur:      animated vertex at the current junction (valid if haveFirst)
    // first:    animated vertex at the start of the ring (valid if haveFirst)
    // zeroUsed: edges that don't cover any halfedge of c1 already used at this junction
    //           (to guarantee termination)
    bool dfs(int pos, const VertexChain & cur, bool haveFirst, const VertexChain & first,
             const std::vector<int> & zeroUsed)
    {
        if(pos == n_ && haveFirst && cur == first && afterMatches())
            return true;

        for(std::size_t k = 0; k < in_.openEdges.size(); ++k)
        {
            const OpenEdge & ie = in_.openEdges[k];

            for(int s = 0; s < 2; ++s)
            {
                const bool side = (s == 0);
                const VertexChain & startAV = side ? ie.start : ie.end;
                const VertexChain & endAV   = side ? ie.end : ie.start;

                if(haveFirst && !(startAV == cur))
                    continue;

                const int len = static_cast<int>(ie.before.size());
                int nextPos = pos;
                std::vector<int> nextZeroUsed;
                if(len == 0)
                {
                    // The inbetween edge grows from a key vertex of t1: it covers no
                    // halfedge of c1, but must be attached at the right junction.
                    if(ie.beforeVertex != junction(pos))
                        continue;
                    const int key = static_cast<int>(k) * 2 + s;
                    if(std::find(zeroUsed.begin(), zeroUsed.end(), key) != zeroUsed.end())
                        continue;
                    nextZeroUsed = zeroUsed;
                    nextZeroUsed.push_back(key);
                }
                else
                {
                    if(pos + len > n_)
                        continue;
                    if(!matchesAt(pos, ie, side))
                        continue;
                    nextPos = pos + len;
                }

                steps_.push_back(Step(static_cast<int>(k), side));
                if(dfs(nextPos, endAV, true, haveFirst ? first : startAV, nextZeroUsed))
                    return true;
                steps_.pop_back();
            }
        }
        return false;
    }
};

// Find how the cycle c1 of face 1 is connected to the cycle c2 of face 2.
inline bool findPlan(const Input & in, const Cyc & c1, const Cyc & c2, CyclePlan & plan)
{
    // 1. Single inbetween vertex (Steiner cycle to Steiner cycle)
    if(c1.kind == VertexCycle && c2.kind == VertexCycle)
    {
        for(std::size_t k = 0; k < in.vertexLinks.size(); ++k)
        {
            const VertexLink & v = in.vertexLinks[k];
            if(v.beforeVertex == c1.vertex && v.afterVertex == c2.vertex)
            {
                plan.kind = CyclePlan::SteinerVertex;
                plan.index = static_cast<int>(k);
                plan.side = true;
                plan.steps.clear();
                return true;
            }
        }
    }

    // 2. Ring of inbetween open edges. It comes before a closed inbetween edge between the same two cycles: the
    //    open edges have been made on purpose, while the closed edge may be what an earlier try left behind.
    if(c1.kind != ClosedEdgeCycle)
    {
        RingSearch search(in, c1, c2);
        std::vector<Step> steps;
        if(search.run(steps))
        {
            plan.kind = CyclePlan::OpenRing;
            plan.steps = steps;
            plan.index = -1;
            plan.side = true;
            return true;
        }
    }

    // 3. A ring in each layer between the frames at which the edges have been keyframed (when the key
    //    edges of an intermediate keyframe are not cut in the same way before and after it): see
    //    "Layered rings" above
    if(findLayeredPlan(in, c1, c2, plan))
        return true;

    // 4. Single inbetween closed edge
    for(std::size_t k = 0; k < in.closedEdges.size(); ++k)
    {
        const ClosedEdge & ie = in.closedEdges[k];
        bool side = true;
        if(matchClosedBefore(c1, ie.before, side) && sameCycleEitherDirection(ie.after, c2))
        {
            plan.kind = CyclePlan::ClosedEdgeNode;
            plan.index = static_cast<int>(k);
            plan.side = side;
            plan.steps.clear();
            return true;
        }
    }

    // 5. Stages of different kinds one after the other (a ring which shrinks into a point, a point which grows
    //    into a ring, a ring which becomes a closed curve...): see "Layered rings" above
    if(findStagedPlan(in, c1, c2, plan))
        return true;

    return false;
}

// Is some part of the inbetween cells covering the given key edge / key vertex of c1?
inline bool isCovered(const Input & in, int cell, bool isVertex)
{
    for(std::size_t k = 0; k < in.openEdges.size(); ++k)
    {
        const OpenEdge & ie = in.openEdges[k];
        if(isVertex)
        {
            if(ie.beforeVertex == cell)
                return true;
        }
        else
        {
            for(std::size_t j = 0; j < ie.before.size(); ++j)
                if(ie.before[j].edge == cell)
                    return true;
        }
    }
    for(std::size_t k = 0; k < in.closedEdges.size(); ++k)
    {
        const Cyc & b = in.closedEdges[k].before;
        if(isVertex)
        {
            if(b.kind == VertexCycle && b.vertex == cell)
                return true;
        }
        else
        {
            for(std::size_t j = 0; j < b.halves.size(); ++j)
                if(b.halves[j].edge == cell)
                    return true;
        }
    }
    if(isVertex)
    {
        for(std::size_t k = 0; k < in.vertexLinks.size(); ++k)
            if(in.vertexLinks[k].beforeVertex == cell)
                return true;
    }
    return false;
}

inline bool assign(const std::vector< std::vector<char> > & feasible,
                   std::size_t i, std::vector<int> & assignment, std::vector<char> & used)
{
    if(i == feasible.size())
        return true;
    for(std::size_t j = 0; j < used.size(); ++j)
    {
        if(feasible[i][j] && !used[j])
        {
            used[j] = 1;
            assignment[i] = static_cast<int>(j);
            if(assign(feasible, i + 1, assignment, used))
                return true;
            used[j] = 0;
            assignment[i] = -1;
        }
    }
    return false;
}

} // namespace detail


// Match every cycle of face 1 with a distinct cycle of face 2.
inline Result match(const Input & in)
{
    using namespace detail;

    Result res;
    const std::size_t n1 = in.cycles1.size();
    const std::size_t n2 = in.cycles2.size();

    if(n1 != n2)
    {
        res.failure.reason = Failure::CycleCountMismatch;
        return res;
    }
    if(n1 == 0)
    {
        res.failure.reason = Failure::Inconsistent;
        return res;
    }

    // Which cycle of face 1 can be connected to which cycle of face 2?
    std::vector< std::vector<CyclePlan> > plans(n1, std::vector<CyclePlan>(n2));
    std::vector< std::vector<char> > feasible(n1, std::vector<char>(n2, 0));
    for(std::size_t i = 0; i < n1; ++i)
    {
        for(std::size_t j = 0; j < n2; ++j)
        {
            if(findPlan(in, in.cycles1[i], in.cycles2[j], plans[i][j]))
            {
                feasible[i][j] = 1;
                plans[i][j].cycle2 = static_cast<int>(j);
            }
        }
    }

    // Find a one-to-one assignment
    std::vector<int> assignment(n1, -1);
    std::vector<char> used(n2, 0);
    if(assign(feasible, 0, assignment, used))
    {
        res.ok = true;
        for(std::size_t i = 0; i < n1; ++i)
            res.plans.push_back(plans[i][assignment[i]]);
        return res;
    }

    // Failure: find out why, to give a meaningful feedback
    for(std::size_t i = 0; i < n1; ++i)
    {
        bool any = false;
        for(std::size_t j = 0; j < n2; ++j)
            if(feasible[i][j])
                any = true;
        if(any)
            continue;

        const Cyc & c1 = in.cycles1[i];
        res.failure.cycle1 = static_cast<int>(i);
        if(c1.kind == VertexCycle)
        {
            if(!isCovered(in, c1.vertex, true))
            {
                res.failure.reason = Failure::MissingInbetween;
                res.failure.cell = c1.vertex;
                res.failure.isVertex = true;
                return res;
            }
        }
        else
        {
            for(std::size_t j = 0; j < c1.halves.size(); ++j)
            {
                if(!isCovered(in, c1.halves[j].edge, false))
                {
                    res.failure.reason = Failure::MissingInbetween;
                    res.failure.cell = c1.halves[j].edge;
                    res.failure.isVertex = false;
                    return res;
                }
            }
        }
        res.failure.reason = Failure::Inconsistent;
        return res;
    }

    // Every cycle has a partner on its own, but not all at once
    res.failure.reason = Failure::Inconsistent;
    return res;
}

// Find how the cycle c1 is connected to the cycle c2 through the inbetween cells in 'in'
// (the cycles of Input are not used: any pair of cycles can be given).
inline bool findPlanForCycles(const Input & in, const Cyc & c1, const Cyc & c2, CyclePlan & plan)
{
    return detail::findPlan(in, c1, c2, plan);
}

// ------------------------ Loops of inbetween open edges ---------------------
//
// Used to turn a selection of inbetween open edges into holes. The ends of each
// edge are animated vertices (identified by the ids of their inbetween vertices).
// The selection must be such that every animated vertex is shared by exactly two
// edge ends: then it decomposes into disjoint loops, each of them being the
// boundary of one hole.

struct EdgeEnds
{
    VertexChain start;
    VertexChain end;
};

struct LoopsResult
{
    bool ok;
    std::vector< std::vector<Step> > loops;   // one ring per loop, in traversal order
    int badEdge;                               // !ok: index of an edge with a free end

    LoopsResult() : ok(false), badEdge(-1) {}
};

namespace detail
{

struct EndEntry
{
    int edge;
    bool isStart;
    EndEntry(int e, bool s) : edge(e), isStart(s) {}
};

} // namespace detail

inline LoopsResult traceLoops(const std::vector<EdgeEnds> & edges)
{
    using namespace detail;

    LoopsResult res;
    const std::size_t n = edges.size();
    if(n == 0)
        return res;

    std::map< VertexChain, std::vector<EndEntry> > incident;
    for(std::size_t i = 0; i < n; ++i)
    {
        incident[edges[i].start].push_back(EndEntry(static_cast<int>(i), true));
        incident[edges[i].end].push_back(EndEntry(static_cast<int>(i), false));
    }

    // Every animated vertex must be shared by exactly two edge ends
    typedef std::map< VertexChain, std::vector<EndEntry> >::const_iterator Iter;
    for(Iter it = incident.begin(); it != incident.end(); ++it)
    {
        if(it->second.size() != 2)
        {
            res.badEdge = it->second[0].edge;
            return res;
        }
    }

    // Walk along the edges
    std::vector<char> visited(n, 0);
    for(std::size_t first = 0; first < n; ++first)
    {
        if(visited[first])
            continue;

        std::vector<Step> loop;
        int e = static_cast<int>(first);
        bool side = true;
        bool closed = false;
        for(std::size_t guard = 0; guard <= n; ++guard)
        {
            loop.push_back(Step(e, side));
            visited[e] = 1;

            const VertexChain & arrival = side ? edges[e].end : edges[e].start;
            const bool arrivedThroughStart = !side;
            const std::vector<EndEntry> & inc = incident.find(arrival)->second;
            const EndEntry & other =
                (inc[0].edge == e && inc[0].isStart == arrivedThroughStart) ? inc[1] : inc[0];

            // Leaving through the start of an edge means going along it (side == true)
            if(other.edge == static_cast<int>(first) && other.isStart)
            {
                closed = true;
                break;
            }
            if(visited[other.edge])
            {
                res.badEdge = other.edge;
                return res;
            }
            e = other.edge;
            side = other.isStart;
        }
        if(!closed)
        {
            res.badEdge = static_cast<int>(first);
            return res;
        }
        res.loops.push_back(loop);
    }

    res.ok = true;
    return res;
}


// ------------------------------- Alignment ----------------------------------
//
// When a closed inbetween edge is created from a cycle to a degenerate cycle
// (a face collapsing to an edge) or to another closed edge, the starting point
// of the second cycle decides which point of the first one goes where. We pick
// the one minimizing the squared distance between corresponding samples, as
// the sampling of closed inbetween edges does (cf. Cycle::sample()).

struct Pt
{
    double x, y;
    Pt() : x(0), y(0) {}
    Pt(double x_, double y_) : x(x_), y(y_) {}
};

inline double signedArea(const std::vector<Pt> & p)
{
    double a = 0;
    const std::size_t n = p.size();
    for(std::size_t i = 0; i < n; ++i)
    {
        const Pt & p0 = p[i];
        const Pt & p1 = p[(i + 1) % n];
        a += p0.x * p1.y - p1.x * p0.y;
    }
    return 0.5 * a;
}

// Cost of pairing fixed[j] with moved[(j + shift) % n]
inline double shiftCost(const std::vector<Pt> & fixed, const std::vector<Pt> & moved, std::size_t shift)
{
    const std::size_t n = fixed.size();
    double cost = 0;
    for(std::size_t j = 0; j < n; ++j)
    {
        const Pt & a = fixed[j];
        const Pt & b = moved[(j + shift) % n];
        const double dx = a.x - b.x;
        const double dy = a.y - b.y;
        cost += dx * dx + dy * dy;
    }
    return cost;
}

struct Alignment
{
    std::size_t candidate;   // index of the chosen candidate
    std::size_t shift;       // number of samples to skip at the start of the candidate
    double cost;
    Alignment() : candidate(0), shift(0), cost(0) {}
};

// Choose among several candidates (e.g. the two orientations of a closed edge)
// and all their circular shifts the one closest to 'fixed'. A candidate
// whose orientation is opposite to the one of 'fixed' is penalized, so that
// faces are not flipped inside out unless there is no other way.
inline Alignment chooseAlignment(const std::vector<Pt> & fixed,
                                 const std::vector< std::vector<Pt> > & candidates)
{
    Alignment best;
    bool first = true;
    const double fixedArea = signedArea(fixed);
    for(std::size_t c = 0; c < candidates.size(); ++c)
    {
        const std::vector<Pt> & cand = candidates[c];
        if(cand.size() != fixed.size() || cand.empty())
            continue;
        const double penalty = (fixedArea * signedArea(cand) < 0) ? 4.0 : 1.0;
        for(std::size_t s = 0; s < cand.size(); ++s)
        {
            const double cost = penalty * shiftCost(fixed, cand, s);
            if(first || cost < best.cost - 1e-12)
            {
                best.candidate = c;
                best.shift = s;
                best.cost = cost;
                first = false;
            }
        }
    }
    return best;
}

// Is the point inside the polygons (even-odd rule over all of them)?
inline bool insideEvenOdd(const std::vector< std::vector<Pt> > & polygons, const Pt & p)
{
    bool inside = false;
    for(std::size_t k = 0; k < polygons.size(); ++k)
    {
        const std::vector<Pt> & poly = polygons[k];
        const std::size_t n = poly.size();
        for(std::size_t i = 0, j = n - 1; i < n; j = i++)
        {
            const Pt & a = poly[i];
            const Pt & b = poly[j];
            if((a.y > p.y) != (b.y > p.y))
            {
                const double x = (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x;
                if(p.x < x)
                    inside = !inside;
            }
        }
    }
    return inside;
}

// ------------------- Chains through intermediate keyframes ------------------
//
// An inbetween cell only goes from one keyframe to the next one. If cells have
// been keyframed at intermediate times, what links two faces is not a single
// inbetween cell but a chain  ie_1 - key cell - ie_2 - ...  (cf. the way
// AnimatedCycle::replaceInbetweenEdge() cuts an inbetween edge in three). A chain
// behaves, for the search above, exactly like one inbetween cell going from the
// first to the last frame: this composes all chains.
//
// Ranks number the frames met on the way from the face (rank 0) to the other
// frame (rank lastRank). The key cell of an intermediate frame is, for an open
// edge, a path of one or several halfedges (a key edge which has been split by key
// vertices becomes a path), for a closed edge, a closed edge, a loop of one or
// several open edges, or a single vertex, and for a vertex a single vertex. The
// inbetween cells before and after the frame must have exactly the same key cell
// (as after AnimatedCycle::replaceEdges()), up to the direction in which it is
// drawn. Other situations (the key cell is cut in several pieces which are then
// inbetweened separately, an edge which shrinks to a vertex and grows again...)
// cannot be followed.

struct ChainLink
{
    int index;   // index of the cell in the array of raw cells
    bool rel;    // traversed in the same direction as the first link of the chain
    ChainLink() : index(-1), rel(true) {}
    ChainLink(int i, bool r) : index(i), rel(r) {}
};
typedef std::vector<ChainLink> Chain;

struct Composed
{
    std::vector<OpenEdge> openEdges;       std::vector<Chain> openChains;
    std::vector<ClosedEdge> closedEdges;   std::vector<Chain> closedChains;
    std::vector<VertexLink> vertexLinks;   std::vector<Chain> vertexChains;
    bool truncated;   // too many chains: some of them have been ignored
    Composed() : truncated(false) {}
};

namespace detail
{

const std::size_t kMaxChains = 4096;

inline Half orientedHalf(const Half & h, bool rel)
{
    return rel ? h : flipped(h);
}

inline void emitOpen(const std::vector<OpenEdge> & raw, const Chain & chain, Composed & res)
{
    const OpenEdge & first = raw[chain.front().index];
    const ChainLink & lastLink = chain.back();
    const OpenEdge & last = raw[lastLink.index];

    OpenEdge e;
    e.id = first.id;
    e.before = first.before;
    e.beforeVertex = first.beforeVertex;
    e.after = lastLink.rel ? last.after : reversedHalves(last.after);
    e.afterVertex = last.afterVertex;
    e.nearRank = first.nearRank;
    e.farRank = last.farRank;
    for(std::size_t i = 0; i < chain.size(); ++i)
    {
        const OpenEdge & r = raw[chain[i].index];
        const VertexChain & s = chain[i].rel ? r.start : r.end;
        const VertexChain & t = chain[i].rel ? r.end : r.start;
        e.start.insert(e.start.end(), s.begin(), s.end());
        e.end.insert(e.end.end(), t.begin(), t.end());
    }
    res.openEdges.push_back(e);
    res.openChains.push_back(chain);
}

inline void extendOpen(const std::vector<OpenEdge> & raw, int lastRank, Chain & chain, Composed & res)
{
    if(res.openEdges.size() >= kMaxChains)
    {
        res.truncated = true;
        return;
    }
    const ChainLink last = chain.back();
    const OpenEdge & l = raw[last.index];
    if(l.farRank == lastRank)
    {
        emitOpen(raw, chain, res);
        return;
    }
    if(l.farRank > lastRank)
        return;
    // To go on, the key cell must be a path of halfedges
    if(l.after.empty() || l.afterVertex != -1)
        return;
    const std::vector<Half> keyPath = last.rel ? l.after : reversedHalves(l.after);
    for(std::size_t m = 0; m < raw.size(); ++m)
    {
        const OpenEdge & next = raw[m];
        if(next.nearRank != l.farRank || next.farRank <= next.nearRank)
            continue;
        if(next.before.size() != keyPath.size() || next.beforeVertex != -1)
            continue;
        for(int r = 0; r < 2; ++r)
        {
            const bool rel = (r == 0);
            const std::vector<Half> candidate = rel ? next.before : reversedHalves(next.before);
            if(!(candidate == keyPath))
                continue;
            chain.push_back(ChainLink(static_cast<int>(m), rel));
            extendOpen(raw, lastRank, chain, res);
            chain.pop_back();
        }
    }
}

inline void emitClosed(const std::vector<ClosedEdge> & raw, const Chain & chain, Composed & res)
{
    const ClosedEdge & first = raw[chain.front().index];
    const ChainLink & lastLink = chain.back();
    const ClosedEdge & last = raw[lastLink.index];

    ClosedEdge e;
    e.id = first.id;
    e.before = first.before;
    e.after = last.after;
    if(e.after.kind == ClosedEdgeCycle && e.after.halves.size() == 1)
    {
        e.after.halves[0] = orientedHalf(last.after.halves[0], lastLink.rel);
    }
    else if(e.after.kind == EdgeListCycle && !lastLink.rel)
    {
        // the loop is traversed in the opposite direction: half j of the reversed loop is the
        // flipped half n-1-j, and it starts where half n-j (circularly) started
        const std::size_t n = last.after.halves.size();
        e.after.halves = reversedHalves(last.after.halves);
        e.after.startVertices.clear();
        if(last.after.startVertices.size() == n)
        {
            for(std::size_t j = 0; j < n; ++j)
                e.after.startVertices.push_back(last.after.startVertices[(n - j) % n]);
        }
    }
    e.nearRank = first.nearRank;
    e.farRank = last.farRank;
    res.closedEdges.push_back(e);
    res.closedChains.push_back(chain);
}

inline void extendClosed(const std::vector<ClosedEdge> & raw, int lastRank, Chain & chain, Composed & res)
{
    if(res.closedEdges.size() >= kMaxChains)
    {
        res.truncated = true;
        return;
    }
    const ChainLink last = chain.back();
    const ClosedEdge & l = raw[last.index];
    if(l.farRank == lastRank)
    {
        emitClosed(raw, chain, res);
        return;
    }
    if(l.farRank > lastRank)
        return;

    if(l.after.kind == ClosedEdgeCycle && l.after.halves.size() == 1)
    {
        const Half h = orientedHalf(l.after.halves[0], last.rel);
        for(std::size_t m = 0; m < raw.size(); ++m)
        {
            const ClosedEdge & next = raw[m];
            if(next.nearRank != l.farRank || next.farRank <= next.nearRank)
                continue;
            if(next.before.kind != ClosedEdgeCycle || next.before.halves.size() != 1)
                continue;
            for(int r = 0; r < 2; ++r)
            {
                const bool rel = (r == 0);
                if(!(orientedHalf(next.before.halves[0], rel) == h))
                    continue;
                chain.push_back(ChainLink(static_cast<int>(m), rel));
                extendClosed(raw, lastRank, chain, res);
                chain.pop_back();
            }
        }
    }
    else if(l.after.kind == EdgeListCycle && !l.after.halves.empty())
    {
        // A loop of open edges (a closed edge which has been split by key vertices)
        const std::vector<Half> keyLoop = last.rel ? l.after.halves : reversedHalves(l.after.halves);
        for(std::size_t m = 0; m < raw.size(); ++m)
        {
            const ClosedEdge & next = raw[m];
            if(next.nearRank != l.farRank || next.farRank <= next.nearRank)
                continue;
            if(next.before.kind != EdgeListCycle || next.before.halves.size() != keyLoop.size())
                continue;
            for(int r = 0; r < 2; ++r)
            {
                const bool rel = (r == 0);
                const std::vector<Half> candidate = rel ? next.before.halves : reversedHalves(next.before.halves);
                if(!isRotationOf(keyLoop, candidate))
                    continue;
                chain.push_back(ChainLink(static_cast<int>(m), rel));
                extendClosed(raw, lastRank, chain, res);
                chain.pop_back();
            }
        }
    }
    else if(l.after.kind == VertexCycle)
    {
        // The closed edge shrinks to a vertex and grows again
        for(std::size_t m = 0; m < raw.size(); ++m)
        {
            const ClosedEdge & next = raw[m];
            if(next.nearRank != l.farRank || next.farRank <= next.nearRank)
                continue;
            if(next.before.kind != VertexCycle || next.before.vertex != l.after.vertex)
                continue;
            chain.push_back(ChainLink(static_cast<int>(m), true));
            extendClosed(raw, lastRank, chain, res);
            chain.pop_back();
        }
    }
}

inline void extendVertex(const std::vector<VertexLink> & raw, int lastRank, Chain & chain, Composed & res)
{
    if(res.vertexLinks.size() >= kMaxChains)
    {
        res.truncated = true;
        return;
    }
    const VertexLink & l = raw[chain.back().index];
    if(l.farRank == lastRank)
    {
        VertexLink v;
        v.id = raw[chain.front().index].id;
        v.beforeVertex = raw[chain.front().index].beforeVertex;
        v.afterVertex = l.afterVertex;
        v.nearRank = raw[chain.front().index].nearRank;
        v.farRank = l.farRank;
        res.vertexLinks.push_back(v);
        res.vertexChains.push_back(chain);
        return;
    }
    if(l.farRank > lastRank)
        return;
    for(std::size_t m = 0; m < raw.size(); ++m)
    {
        const VertexLink & next = raw[m];
        if(next.nearRank != l.farRank || next.farRank <= next.nearRank || next.beforeVertex != l.afterVertex)
            continue;
        chain.push_back(ChainLink(static_cast<int>(m), true));
        extendVertex(raw, lastRank, chain, res);
        chain.pop_back();
    }
}

} // namespace detail

// The raw cells are all the inbetween cells met when going from the face to the
// other frame; the chains start at rank 0 and end at lastRank.
inline Composed composeChains(const std::vector<OpenEdge> & open,
                              const std::vector<ClosedEdge> & closed,
                              const std::vector<VertexLink> & vertices,
                              int lastRank)
{
    Composed res;
    for(std::size_t k = 0; k < open.size(); ++k)
    {
        if(open[k].nearRank != 0 || open[k].farRank <= 0)
            continue;
        Chain chain(1, ChainLink(static_cast<int>(k), true));
        detail::extendOpen(open, lastRank, chain, res);
    }
    for(std::size_t k = 0; k < closed.size(); ++k)
    {
        if(closed[k].nearRank != 0 || closed[k].farRank <= 0)
            continue;
        Chain chain(1, ChainLink(static_cast<int>(k), true));
        detail::extendClosed(closed, lastRank, chain, res);
    }
    for(std::size_t k = 0; k < vertices.size(); ++k)
    {
        if(vertices[k].nearRank != 0 || vertices[k].farRank <= 0)
            continue;
        Chain chain(1, ChainLink(static_cast<int>(k), true));
        detail::extendVertex(vertices, lastRank, chain, res);
    }
    return res;
}

// ----------------- Orientation of an inbetween open edge --------------------
//
// An inbetween open edge goes from a path P1 (first frame) to a path P2 (second
// frame). P1 has the ends s1 and t1, P2 the ends s2 and t2. Either s1 goes to s2
// and t1 to t2 ("same"), or s1 goes to t2 and t1 to s2 ("cross": P2 is used
// the other way round). The original code decides with the tangents of the
// edges (and the setting "inverse direction"); here, the decision is taken
// from the correspondence of the end vertices instead, which is the only one
// which can not flip by itself:
//   - the vertices selected by the user (one end in each frame), or
//   - the inbetween vertices which already connect the ends.

enum OpenOrientation
{
    OrientUndecided,
    OrientSame,
    OrientCross
};

// linkXY: the end X of P1 is already connected to the end Y of P2
// (S = start, T = end). The orientation with more connected ends wins.
inline OpenOrientation orientationFromLinks(bool linkSS, bool linkTT, bool linkST, bool linkTS)
{
    const int same = (linkSS ? 1 : 0) + (linkTT ? 1 : 0);
    const int cross = (linkST ? 1 : 0) + (linkTS ? 1 : 0);
    if(same > cross)
        return OrientSame;
    if(cross > same)
        return OrientCross;
    return OrientUndecided;
}

// h1 (first frame) and h2 (second frame) are the vertices the user wants to be
// connected. Undecided if one of them is not an end of its path.
inline OpenOrientation orientationFromHint(int h1, int h2, int s1, int t1, int s2, int t2)
{
    const bool isStart1 = (h1 == s1), isEnd1 = (h1 == t1);
    const bool isStart2 = (h2 == s2), isEnd2 = (h2 == t2);
    if(!(isStart1 || isEnd1) || !(isStart2 || isEnd2) || s1 == t1 || s2 == t2)
        return OrientUndecided;
    return (isStart1 == isStart2) ? OrientSame : OrientCross;
}

// Existing inbetween vertices as a graph: from a key vertex, each inbetween
// vertex goes to a key vertex of a later frame.
struct VertexStep
{
    int inbetweenVertex;   // id of the inbetween vertex
    int to;                // id of its after vertex
};

// Shortest chain of inbetween vertices (their ids, in time order) from the key vertex
// 'from' to the key vertex 'to', possibly through key vertices of intermediate
// frames; empty if there is none. 'steps(v)' returns the steps leaving the key
// vertex v, in a deterministic order (the first found among the shortest is kept).
template<typename Steps>
std::vector<int> shortestVertexChain(Steps & steps, int from, int to)
{
    std::vector<int> chain;
    if(from == to)
        return chain;
    std::map<int, std::pair<int, int> > parent;   // vertex -> (previous vertex, inbetween vertex used)
    std::vector<int> queue(1, from);
    parent[from] = std::make_pair(from, -1);
    for(std::size_t head = 0; head < queue.size(); ++head)
    {
        const int v = queue[head];
        const std::vector<VertexStep> next = steps(v);
        for(std::size_t i = 0; i < next.size(); ++i)
        {
            const int w = next[i].to;
            if(parent.find(w) != parent.end())
                continue;
            parent[w] = std::make_pair(v, next[i].inbetweenVertex);
            if(w == to)
            {
                for(int cur = to; cur != from; cur = parent[cur].first)
                    chain.push_back(parent[cur].second);
                std::reverse(chain.begin(), chain.end());
                return chain;
            }
            queue.push_back(w);
        }
    }
    return chain;
}

// ---------------------- Pairing of the cycles of two faces ------------------
//
// When the cycles of two faces are not connected by existing inbetween cells,
// each cycle of the first face is paired with one of the second face. The
// pairs which are already connected cost nothing; for the others, cycles of
// similar size and position are preferred (the outer boundary goes to the outer
// boundary, a hole to the closest hole).

struct Shape
{
    double area;      // absolute value of the area
    double cx, cy;    // center (mean of the samples)
    double radius;    // largest distance from the center to a sample
    Shape() : area(0), cx(0), cy(0), radius(0) {}
};

inline Shape shapeOf(const std::vector<Pt> & p)
{
    Shape s;
    if(p.empty())
        return s;
    for(std::size_t i = 0; i < p.size(); ++i)
    {
        s.cx += p[i].x;
        s.cy += p[i].y;
    }
    s.cx /= static_cast<double>(p.size());
    s.cy /= static_cast<double>(p.size());
    for(std::size_t i = 0; i < p.size(); ++i)
    {
        const double dx = p[i].x - s.cx;
        const double dy = p[i].y - s.cy;
        s.radius = std::max(s.radius, std::sqrt(dx * dx + dy * dy));
    }
    s.area = std::fabs(signedArea(p));
    return s;
}

// Dissimilarity of two cycles: 0 if identical, and at most 11
inline double shapeDistance(const Shape & a, const Shape & b)
{
    const double dx = a.cx - b.cx;
    const double dy = a.cy - b.cy;
    const double d = std::sqrt(dx * dx + dy * dy) / (a.radius + b.radius + 1e-9);
    const double sa = std::sqrt(a.area);
    const double sb = std::sqrt(b.area);
    const double r = std::fabs(sa - sb) / (sa + sb + 1e-9);
    return r + std::min(d, 10.0);
}

// One-to-one assignment of the rows of a square cost matrix to its columns,
// minimizing the total cost (all permutations up to 7 rows, then greedily).
inline std::vector<int> assignMinCost(const std::vector< std::vector<double> > & cost)
{
    const std::size_t n = cost.size();
    std::vector<int> best(n, -1);
    if(n == 0)
        return best;

    if(n <= 7)
    {
        std::vector<int> perm(n);
        for(std::size_t i = 0; i < n; ++i)
            perm[i] = static_cast<int>(i);
        double bestCost = 0;
        bool first = true;
        do
        {
            double c = 0;
            for(std::size_t i = 0; i < n; ++i)
                c += cost[i][perm[i]];
            if(first || c < bestCost - 1e-12)
            {
                first = false;
                bestCost = c;
                best = perm;
            }
        }
        while(std::next_permutation(perm.begin(), perm.end()));
        return best;
    }

    std::vector<char> rowDone(n, 0), colDone(n, 0);
    for(std::size_t step = 0; step < n; ++step)
    {
        std::size_t bi = 0, bj = 0;
        double bc = 0;
        bool first = true;
        for(std::size_t i = 0; i < n; ++i)
        {
            if(rowDone[i])
                continue;
            for(std::size_t j = 0; j < n; ++j)
            {
                if(colDone[j])
                    continue;
                if(first || cost[i][j] < bc)
                {
                    first = false;
                    bc = cost[i][j];
                    bi = i;
                    bj = j;
                }
            }
        }
        rowDone[bi] = 1;
        colDone[bj] = 1;
        best[bi] = static_cast<int>(bj);
    }
    return best;
}

// Assignment of the rows of a rectangular cost matrix (numColumns columns) to distinct columns, with
// min(rows, columns) pairs and the smallest total cost (Hungarian algorithm). res[i] is the column of
// the row i, or -1 for a row left over (when there are more rows than columns). Used when the two faces
// don't have the same number of boundary cycles: the cycles left over are the ones which are ignored.
inline std::vector<int> assignRect(const std::vector< std::vector<double> > & cost, std::size_t numColumns)
{
    const std::size_t n = cost.size();
    const std::size_t m = numColumns;
    std::vector<int> res(n, -1);
    if(n == 0 || m == 0)
        return res;
    if(n > m)
    {
        // The columns play the role of the rows
        std::vector< std::vector<double> > t(m, std::vector<double>(n, 0.0));
        for(std::size_t i = 0; i < n; ++i)
            for(std::size_t j = 0; j < m && j < cost[i].size(); ++j)
                t[j][i] = cost[i][j];
        const std::vector<int> r = assignRect(t, n);
        for(std::size_t j = 0; j < m; ++j)
            if(r[j] >= 0)
                res[static_cast<std::size_t>(r[j])] = static_cast<int>(j);
        return res;
    }

    // n <= m: every row gets a column
    const double inf = 1e300;
    std::vector<double> u(n + 1, 0.0), v(m + 1, 0.0);
    std::vector<std::size_t> p(m + 1, 0), way(m + 1, 0);
    for(std::size_t i = 1; i <= n; ++i)
    {
        p[0] = i;
        std::size_t j0 = 0;
        std::vector<double> minv(m + 1, inf);
        std::vector<char> used(m + 1, 0);
        do
        {
            used[j0] = 1;
            const std::size_t i0 = p[j0];
            double delta = inf;
            std::size_t j1 = 0;
            for(std::size_t j = 1; j <= m; ++j)
            {
                if(used[j])
                    continue;
                double c = (j - 1 < cost[i0 - 1].size()) ? cost[i0 - 1][j - 1] : 1e12;
                if(!(c > -1e12 && c < 1e12))
                    c = 1e12;   // (also NaN)
                const double cur = c - u[i0] - v[j];
                if(cur < minv[j])
                {
                    minv[j] = cur;
                    way[j] = j0;
                }
                if(minv[j] < delta)
                {
                    delta = minv[j];
                    j1 = j;
                }
            }
            for(std::size_t j = 0; j <= m; ++j)
            {
                if(used[j])
                {
                    u[p[j]] += delta;
                    v[j] -= delta;
                }
                else
                {
                    minv[j] -= delta;
                }
            }
            j0 = j1;
        }
        while(p[j0] != 0);
        do
        {
            const std::size_t j1 = way[j0];
            p[j0] = p[j1];
            j0 = j1;
        }
        while(j0 != 0);
    }
    for(std::size_t j = 1; j <= m; ++j)
        if(p[j] != 0)
            res[p[j] - 1] = static_cast<int>(j - 1);
    return res;
}

// ------------------------- Depth (stacking) of faces ------------------------
//
// VPaint draws the cells of a layer in the order of one list (VAC::zOrdering_,
// bottom to top, saved in the file). The depth of a face is a number typed by the
// user: the larger, the closer to the front. The stacking is the list sorted so
// that the faces come in the order of their depths (faces with the same depth
// keep the order they have). Two rules keep the drawing meaningful:
//
//   - a face moves together with the cells which follow it in the list up to the
//     next face, if they belong to its boundary (its edges, their vertices):
//     the outline of a face which goes behind another one goes behind it too;
//   - the other cells (free strokes, ...) do not move, and a cell is never left
//     below a face it is the boundary of (a shared edge goes above both faces).

// One cell of the stacking order of a layer (bottom to top)
struct DepthCell
{
    int id;
    bool isFace;                // key face or inbetween face
    double depth;               // depth of the face (not used if !isFace)
    std::vector<int> boundary;  // ids of the cells of its spatial boundary
};

inline double sanitizedDepth(double depth)
{
    return (depth != depth) ? 0.0 : depth;   // NaN would break the sorting
}

// Stable topological repair: returns the order (of indices) closest to `order`
// in which every cell comes before the cells of its boundary (below[c]).
// If `order` already is such an order, it is returned as it is.
inline std::vector<int> repairBoundaryOrder(const std::vector<int> & order,
                                            const std::vector<std::vector<int> > & below)
{
    const int n = static_cast<int>(order.size());
    std::vector<int> position(n, 0);
    for(int p = 0; p < n; ++p)
        position[order[p]] = p;

    // waiting[b] = number of cells which must still come before b
    std::vector<int> waiting(n, 0);
    for(int c = 0; c < n; ++c)
        for(std::size_t k = 0; k < below[c].size(); ++k)
            ++waiting[below[c][k]];

    typedef std::pair<int, int> Entry;   // (position, cell)
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry> > ready;
    for(int c = 0; c < n; ++c)
        if(waiting[c] == 0)
            ready.push(Entry(position[c], c));

    std::vector<int> result;
    result.reserve(n);
    std::vector<char> done(n, 0);
    while(!ready.empty())
    {
        const int c = ready.top().second;
        ready.pop();
        result.push_back(c);
        done[c] = 1;
        for(std::size_t k = 0; k < below[c].size(); ++k)
        {
            const int b = below[c][k];
            if(--waiting[b] == 0)
                ready.push(Entry(position[b], b));
        }
    }

    // Cycle in the boundary relation (cannot happen): leave the others where they are
    if(static_cast<int>(result.size()) < n)
        for(int p = 0; p < n; ++p)
            if(!done[order[p]])
                result.push_back(order[p]);
    return result;
}

// New stacking (ids, bottom to top) of the cells given bottom to top.
// Returns the same order if the faces are already in the order of their depths.
inline std::vector<int> reorderByDepth(const std::vector<DepthCell> & cells)
{
    const int n = static_cast<int>(cells.size());
    std::vector<int> ids(n, 0);
    for(int i = 0; i < n; ++i)
        ids[i] = cells[i].id;
    if(n < 2)
        return ids;

    std::map<int, int> indexOfId;
    for(int i = 0; i < n; ++i)
        indexOfId[cells[i].id] = i;

    // Spatial boundary as indices (no duplicates, no self reference)
    std::vector<std::vector<int> > below(n);
    for(int i = 0; i < n; ++i)
    {
        for(std::size_t k = 0; k < cells[i].boundary.size(); ++k)
        {
            std::map<int, int>::const_iterator it = indexOfId.find(cells[i].boundary[k]);
            if(it != indexOfId.end() && it->second != i)
                below[i].push_back(it->second);
        }
        std::sort(below[i].begin(), below[i].end());
        below[i].erase(std::unique(below[i].begin(), below[i].end()), below[i].end());
    }

    // The faces and their closure are the cells which are moved
    std::vector<char> moved(n, 0);
    std::vector<int> pending;
    for(int i = 0; i < n; ++i)
    {
        if(cells[i].isFace)
        {
            moved[i] = 1;
            pending.push_back(i);
        }
    }
    while(!pending.empty())
    {
        const int i = pending.back();
        pending.pop_back();
        for(std::size_t k = 0; k < below[i].size(); ++k)
        {
            const int j = below[i][k];
            if(!moved[j])
            {
                moved[j] = 1;
                pending.push_back(j);
            }
        }
    }

    // Cut the moved cells into runs: a face and the moved cells which follow it
    std::vector<int> sequence;                  // moved cells, bottom to top
    std::vector<int> leading;                   // moved cells below the first face
    std::vector<std::vector<int> > runs;
    std::vector<double> runDepth;
    for(int i = 0; i < n; ++i)
    {
        if(!moved[i])
            continue;
        sequence.push_back(i);
        if(cells[i].isFace)
        {
            runs.push_back(std::vector<int>(1, i));
            runDepth.push_back(sanitizedDepth(cells[i].depth));
        }
        else if(runs.empty())
            leading.push_back(i);
        else
            runs.back().push_back(i);
    }

    // Stable sort of the runs by depth
    std::vector<int> runOrder(runs.size(), 0);
    for(std::size_t r = 0; r < runs.size(); ++r)
        runOrder[r] = static_cast<int>(r);
    std::stable_sort(runOrder.begin(), runOrder.end(),
                     [&runDepth](int a, int b) { return runDepth[a] < runDepth[b]; });

    std::vector<int> sorted(leading);
    for(std::size_t r = 0; r < runOrder.size(); ++r)
        sorted.insert(sorted.end(), runs[runOrder[r]].begin(), runs[runOrder[r]].end());
    if(sorted == sequence)
        return ids;     // nothing to do

    // The moved cells take the places of the moved cells, the others stay
    std::vector<int> order(n, 0);
    std::size_t next = 0;
    for(int i = 0; i < n; ++i)
        order[i] = moved[i] ? sorted[next++] : i;

    order = repairBoundaryOrder(order, below);

    std::vector<int> result(n, 0);
    for(int p = 0; p < n; ++p)
        result[p] = cells[order[p]].id;
    return result;
}

// ---------------- Depth numbers: parsing, display, undo history --------------

// Parses "12", "-3.5", "+0.25", ".5", "2,5" (at most 9 digits before and 6 after the
// separator). Independent of the locale.
inline bool parseDepth(const std::string & text, double & value)
{
    std::size_t i = 0;
    std::size_t n = text.size();
    while(i < n && (text[i] == ' ' || text[i] == '\t'))
        ++i;
    while(n > i && (text[n - 1] == ' ' || text[n - 1] == '\t'))
        --n;

    bool negative = false;
    if(i < n && (text[i] == '+' || text[i] == '-'))
    {
        negative = (text[i] == '-');
        ++i;
    }

    double integerPart = 0;
    int integerDigits = 0;
    while(i < n && text[i] >= '0' && text[i] <= '9')
    {
        integerPart = integerPart * 10 + (text[i] - '0');
        ++integerDigits;
        ++i;
        if(integerDigits > 9)
            return false;
    }

    double fraction = 0;
    double scale = 1;
    int fractionDigits = 0;
    if(i < n && (text[i] == '.' || text[i] == ','))
    {
        ++i;
        while(i < n && text[i] >= '0' && text[i] <= '9')
        {
            fraction = fraction * 10 + (text[i] - '0');
            scale *= 10;
            ++fractionDigits;
            ++i;
            if(fractionDigits > 6)
                return false;
        }
    }

    if(i != n || (integerDigits == 0 && fractionDigits == 0))
        return false;

    double v = integerPart + fraction / scale;
    value = (v == 0) ? 0.0 : (negative ? -v : v);
    return true;
}

// "5", "-2.5", "0.125": at most six decimals, without trailing zeros.
// Independent of the locale.
inline std::string formatDepth(double value)
{
    value = sanitizedDepth(value);
    const bool negative = value < 0;
    double a = negative ? -value : value;
    if(a > 999999999.0)
        a = 999999999.0;
    long long scaled = static_cast<long long>(std::floor(a * 1000000.0 + 0.5));
    long long integerPart = scaled / 1000000;
    long long fraction = scaled % 1000000;

    std::string integerText;
    if(integerPart == 0)
        integerText = "0";
    while(integerPart > 0)
    {
        integerText.insert(integerText.begin(), static_cast<char>('0' + integerPart % 10));
        integerPart /= 10;
    }

    std::string result;
    if(negative && scaled != 0)
        result += '-';
    result += integerText;
    if(fraction != 0)
    {
        char digits[6];
        for(int k = 5; k >= 0; --k)
        {
            digits[k] = static_cast<char>('0' + fraction % 10);
            fraction /= 10;
        }
        int length = 6;
        while(length > 0 && digits[length - 1] == '0')
            --length;
        result += '.';
        result.append(digits, static_cast<std::size_t>(length));
    }
    return result;
}

// True (and the value) if all the values are the same
inline bool commonDepth(const std::vector<double> & values, double & common)
{
    if(values.empty())
        return false;
    for(std::size_t i = 1; i < values.size(); ++i)
        if(!(values[i] == values[0]))
            return false;
    common = values[0];
    return true;
}

// The depth numbers typed by the user, face id -> depth (a face without number
// has its default depth), for each layer.
//
// Undo/redo replaces all the cells of the scene by copies (same ids, same
// stacking), and the file only keeps the stacking. So the numbers are kept
// with the stacking they went with: after each change, the table is stored under
// the stacking (the list of the cell ids, bottom to top) which resulted, and
// when the stacking of the layer is one of those, the table of that moment is
// brought back. This follows undo and redo.
typedef std::map<int, double> DepthMap;

// The numbers only mean something while the stacking agrees with them. Forgets the numbers
// of the faces which do not exist anymore and, if the remaining ones are not in the order of
// the stacking any more (it was changed by something else than the depth box: the raise and
// lower commands of VPaint, another document, ...), all of them: the stacking is what counts.
// `faces` are the ids of the faces of the layer, bottom to top.
inline void validateDepths(DepthMap & table, const std::vector<int> & faces)
{
    const std::set<int> existing(faces.begin(), faces.end());
    for(DepthMap::iterator it = table.begin(); it != table.end(); )
    {
        if(existing.count(it->first) == 0)
            table.erase(it++);
        else
            ++it;
    }

    bool first = true;
    double last = 0;
    for(std::size_t i = 0; i < faces.size(); ++i)
    {
        DepthMap::const_iterator it = table.find(faces[i]);
        if(it == table.end())
            continue;
        const double depth = sanitizedDepth(it->second);
        if(!first && depth < last)
        {
            table.clear();
            return;
        }
        first = false;
        last = depth;
    }
}

class DepthStore
{
public:
    DepthMap & current(int layer)
    {
        return layers_[layer].current;
    }

    void sync(int layer, const std::vector<int> & stacking)
    {
        std::map<int, PerLayer>::iterator l = layers_.find(layer);
        if(l == layers_.end())
            return;
        Versions::const_iterator v = l->second.versions.find(stacking);
        if(v != l->second.versions.end())
            l->second.current = v->second;
    }

    void remember(int layer, const std::vector<int> & stacking)
    {
        PerLayer & l = layers_[layer];
        std::pair<Versions::iterator, bool> inserted =
                l.versions.insert(std::make_pair(stacking, l.current));
        if(inserted.second)
        {
            l.history.push_back(stacking);
            while(l.history.size() > maxVersions())
            {
                l.versions.erase(l.history.front());
                l.history.pop_front();
            }
        }
        else
        {
            inserted.first->second = l.current;
        }
    }

    std::size_t versionCount(int layer) const
    {
        std::map<int, PerLayer>::const_iterator l = layers_.find(layer);
        return (l == layers_.end()) ? 0 : l->second.versions.size();
    }

    static std::size_t maxVersions() { return 100; }

private:
    typedef std::map<std::vector<int>, DepthMap> Versions;
    struct PerLayer
    {
        DepthMap current;
        Versions versions;
        std::deque<std::vector<int> > history;
    };
    std::map<int, PerLayer> layers_;
};


// ------------------------------ Paint bucket --------------------------------
//
// The original paint bucket looks for the face under the cursor by walking along the
// edges (KeyHalfedge::next()) and gives up as soon as the walk is not a simple cycle,
// when it meets an edge it can not classify, or when two edges leave a vertex in
// almost the same direction. On busy drawings this fails most of the time, and the
// click then paints the background instead.
//
// Here, the faces are computed the way a planar map is: all the key edges of the frame
// are put in a graph (vertices = key vertices, edges = key edges, with their sampling),
//   1. the edges which are not on any cycle (dangling strokes, "antennas", and the
//      tree-like parts joining two drawings) are removed: they do not bound any
//      area, and they are the reason why walks fail;
//   2. the halfedges leaving each vertex are sorted by angle, and following the
//      "next halfedge" rule (the first one clockwise after the one we came by) cuts
//      the set of halfedges into closed walks, each of them being the boundary of one
//      face of the map (counter-clockwise, area > 0) or the outside of a connected
//      component (clockwise, area < 0);
//   3. the face under the cursor is bounded, on the outside, by the smallest
//      counter-clockwise walk containing the cursor; its holes are the outsides of the
//      connected components which are directly inside it (nothing smaller in between).
// Orientation does not matter in the end: the faces of VPaint are filled with the
// even-odd rule.

struct PbEdge
{
    int id;                  // id of the key edge
    int start;               // id of its start key vertex (-1 for a closed edge)
    int end;                 // id of its end key vertex (-1 for a closed edge)
    std::vector<Pt> pts;     // sampling, from start to end

    PbEdge() : id(-1), start(-1), end(-1) {}
    bool isClosed() const { return start < 0 || end < 0; }
};

struct PbFace
{
    std::vector<Half> outer;                     // outer boundary: halfedges of a closed walk
    std::vector< std::vector<Half> > holes;      // one closed walk per hole
    double area;                                 // area inside the outer boundary
    PbFace() : area(0) {}
};

namespace detail
{

// Neither NaN nor infinite
inline bool isFinite(double v)
{
    return v == v && v - v == 0;
}

// Is the point inside the polygon (even-odd rule)?
inline bool insidePolygon(const std::vector<Pt> & poly, const Pt & p)
{
    bool inside = false;
    const std::size_t n = poly.size();
    for(std::size_t i = 0, j = n - 1; i < n; j = i++)
    {
        const Pt & a = poly[i];
        const Pt & b = poly[j];
        if((a.y > p.y) != (b.y > p.y))
        {
            const double x = (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x;
            if(p.x < x)
                inside = !inside;
        }
    }
    return inside;
}

} // namespace detail

class PlanarMap
{
public:
    // Edges with fewer than two points (three for a closed edge) are ignored.
    explicit PlanarMap(const std::vector<PbEdge> & input)
    {
        build(input);
    }

    // The face of the map which contains p. Returns false if p is outside of all the cycles.
    bool faceAt(const Pt & p, PbFace & out) const
    {
        out = PbFace();

        // Smallest counter-clockwise walk containing p
        int best = -1;
        for(std::size_t k = 0; k < inner_.size(); ++k)
        {
            const Orbit & o = orbits_[inner_[k]];
            if(!o.contains(p))
                continue;
            if(detail::insidePolygon(o.poly, p))
            {
                best = inner_[k];
                break;
            }
        }
        if(best < 0)
            return false;

        const Orbit & face = orbits_[best];
        out.area = face.area;
        out.outer = halfedgesOf(face);

        // Holes: the outsides of the components directly inside the face
        for(std::size_t c = 0; c < outerOf_.size(); ++c)
        {
            if(outerOf_[c] < 0 || static_cast<int>(c) == face.comp)
                continue;
            const Orbit & o = orbits_[outerOf_[c]];
            if(!face.containsBox(o))
                continue;
            if(!detail::insidePolygon(face.poly, o.probe))
                continue;
            bool direct = true;
            for(std::size_t k = 0; k < inner_.size(); ++k)
            {
                const Orbit & q = orbits_[inner_[k]];
                if(!(q.area < face.area))
                    break;
                if(q.comp == static_cast<int>(c) || q.comp == face.comp)
                    continue;
                if(!q.contains(o.probe))
                    continue;
                if(detail::insidePolygon(q.poly, o.probe))
                {
                    direct = false;
                    break;
                }
            }
            if(direct)
                out.holes.push_back(halfedgesOf(o));
        }
        return true;
    }

    std::size_t numFaces() const { return inner_.size(); }
    std::size_t numKeptEdges() const { return numKept_; }

private:
    struct Orbit
    {
        std::vector<int> hids;       // halfedges, in the order of the walk
        std::vector<Pt> poly;        // the walk, as a polygon
        double area;                 // signed
        double minx, miny, maxx, maxy;
        int comp;                    // connected component
        Pt probe;                    // a point of the walk

        Orbit() : area(0), minx(0), miny(0), maxx(0), maxy(0), comp(-1) {}
        bool contains(const Pt & p) const
        {
            return p.x >= minx && p.x <= maxx && p.y >= miny && p.y <= maxy;
        }
        bool containsBox(const Orbit & o) const
        {
            return o.minx >= minx && o.maxx <= maxx && o.miny >= miny && o.maxy <= maxy;
        }
    };

    struct Key
    {
        double angle;     // direction in which the halfedge leaves its vertex
        double bend;      // tie-breaker: direction of its far end, relative to 'angle'
        int hid;
        bool operator<(const Key & o) const
        {
            if(angle != o.angle)
                return angle < o.angle;
            if(bend != o.bend)
                return bend < o.bend;
            return hid < o.hid;
        }
    };

    // The halfedges leaving a vertex, in the order in which they are around it
    struct Around
    {
        std::vector<Key> keys;
        double radius;    // radius of the disk on which the directions have been measured
        double step;      // spacing of the samples
        Around() : radius(0), step(0) {}
    };

    std::vector<PbEdge> edges_;           // the edges kept (no bridge, valid)
    std::vector<int> startV_;             // compressed vertex ids (-1: closed edge)
    std::vector<int> endV_;
    std::vector< std::vector<int> > rot_; // halfedges leaving each vertex, by increasing angle
    std::vector<int> posInRot_;           // by halfedge
    std::vector<Orbit> orbits_;
    std::vector<int> inner_;              // counter-clockwise walks, by increasing area
    std::vector<int> outerOf_;            // by component: its outer walk (-1: none)
    std::size_t numKept_;

    // halfedge h = 2 * e + (side ? 0 : 1)
    static int hidOf(int e, bool side) { return 2 * e + (side ? 0 : 1); }

    // Point k of the halfedge, in the direction of the walk
    const Pt & pointOf(int hid, std::size_t k) const
    {
        const PbEdge & e = edges_[hid / 2];
        return (hid % 2 == 0) ? e.pts[k] : e.pts[e.pts.size() - 1 - k];
    }

    std::vector<Half> halfedgesOf(const Orbit & o) const
    {
        std::vector<Half> res;
        res.reserve(o.hids.size());
        for(std::size_t i = 0; i < o.hids.size(); ++i)
            res.push_back(Half(edges_[o.hids[i] / 2].id, o.hids[i] % 2 == 0));
        return res;
    }

    int nextOf(int hid) const
    {
        const int e = hid / 2;
        if(startV_[e] < 0)
            return hid;     // closed edge: the walk is the edge itself
        const int rev = hid ^ 1;
        const int v = (rev % 2 == 0) ? startV_[e] : endV_[e];   // where rev leaves, where hid arrives
        const std::vector<int> & r = rot_[v];
        const std::size_t deg = r.size();
        return r[(static_cast<std::size_t>(posInRot_[rev]) + deg - 1) % deg];
    }

    static int findRoot(std::vector<int> & parent, int v)
    {
        while(parent[v] != v)
        {
            parent[v] = parent[parent[v]];
            v = parent[v];
        }
        return v;
    }

    // The largest distance from its first point at which the halfedge goes
    double reachOf(int hid) const
    {
        const std::size_t n = edges_[hid / 2].pts.size();
        const Pt & c = pointOf(hid, 0);
        double best = 0;
        for(std::size_t k = 1; k < n; ++k)
        {
            const Pt & p = pointOf(hid, k);
            const double dx = p.x - c.x, dy = p.y - c.y;
            best = std::max(best, std::sqrt(dx * dx + dy * dy));
        }
        return best;
    }

    // Mean length of the first segments of the halfedge: the spacing of its samples
    double stepOf(int hid) const
    {
        const std::size_t n = edges_[hid / 2].pts.size();
        const std::size_t m = std::min<std::size_t>(n - 1, 40);
        double sum = 0;
        for(std::size_t k = 0; k < m; ++k)
        {
            const Pt & a = pointOf(hid, k);
            const Pt & b = pointOf(hid, k + 1);
            const double dx = b.x - a.x, dy = b.y - a.y;
            sum += std::sqrt(dx * dx + dy * dy);
        }
        return m > 0 ? sum / static_cast<double>(m) : 0.0;
    }

    // Direction of the first segment which is not a point
    double firstSegmentAngleOf(int hid, double eps) const
    {
        const std::size_t n = edges_[hid / 2].pts.size();
        const Pt & p0 = pointOf(hid, 0);
        for(std::size_t k = 1; k < n; ++k)
        {
            const Pt & q = pointOf(hid, k);
            const double dx = q.x - p0.x, dy = q.y - p0.y;
            if(std::fabs(dx) > eps || std::fabs(dy) > eps)
                return std::atan2(dy, dx);
        }
        return 0;
    }

    // Direction in which the halfedge leaves the disk of radius r around its first point:
    // the angle of the point where its polyline first reaches the circle.
    double exitAngleOf(int hid, double r) const
    {
        const std::size_t n = edges_[hid / 2].pts.size();
        const Pt & c = pointOf(hid, 0);
        const Pt * prev = &c;
        for(std::size_t k = 1; k < n; ++k)
        {
            const Pt & p = pointOf(hid, k);
            const double dx = p.x - c.x, dy = p.y - c.y;
            if(dx * dx + dy * dy >= r * r)
            {
                // the crossing of the circle, on the segment from prev (inside the disk) to p
                const double ux = p.x - prev->x, uy = p.y - prev->y;
                const double wx = prev->x - c.x, wy = prev->y - c.y;
                const double a = ux * ux + uy * uy;
                const double b = 2 * (wx * ux + wy * uy);
                const double cc = wx * wx + wy * wy - r * r;
                double disc = b * b - 4 * a * cc;
                if(disc < 0)
                    disc = 0;
                double t = (a > 0) ? (-b + std::sqrt(disc)) / (2 * a) : 1.0;
                t = std::min(1.0, std::max(0.0, t));
                return std::atan2(wy + t * uy, wx + t * ux);
            }
            prev = &p;
        }
        const Pt & last = pointOf(hid, n - 1);
        return std::atan2(last.y - c.y, last.x - c.x);
    }

    // The halfedges leaving a vertex, sorted by the direction in which they leave it.
    //
    // This direction is not the one of the first segment of the sampling. A stroke which is drawn by
    // hand often starts with a small hook, and two strokes which leave the same vertex may even cross
    // each other a few pixels away from it: the first segments then come in the wrong order, the walks
    // around the faces do not close properly, and the faces of the whole drawing are lost. Here, the
    // direction is the one in which the halfedge leaves a small disk around the vertex (a few tens of
    // samples wide): when the edges do not cross each other in the disk, this is the order in which they
    // leave the vertex; when they do, it is the order they have once they have crossed, which is the one
    // the eye sees. If two halfedges still leave the disk too close to each other, the disk is widened.
    Around orderAround(const std::vector<int> & hids, double scale, double eps) const
    {
        const double pi = 3.14159265358979323846;
        const std::size_t num = hids.size();
        Around res;
        std::vector<Key> keys(num);
        if(num == 0)
            return res;

        double reachMin = 0, step = 0;
        for(std::size_t i = 0; i < num; ++i)
        {
            const double reach = reachOf(hids[i]);
            if(i == 0 || reach < reachMin)
                reachMin = reach;
            step = std::max(step, stepOf(hids[i]));
        }
        const double rMax = 0.9 * reachMin;     // every halfedge goes beyond this radius
        double r = std::min(0.5 * reachMin, std::max(16.0 * step, 0.008 * scale));
        const bool usable = r > 4 * eps;

        for(int attempt = 0; ; ++attempt)
        {
            for(std::size_t i = 0; i < num; ++i)
            {
                keys[i].hid = hids[i];
                keys[i].angle = usable ? exitAngleOf(hids[i], r) : firstSegmentAngleOf(hids[i], eps);
            }
            if(!usable || num < 2 || attempt >= 6 || rMax <= r)
                break;
            // smallest gap between two consecutive directions, as a length on the circle
            std::vector<double> angles(num);
            for(std::size_t i = 0; i < num; ++i)
                angles[i] = keys[i].angle;
            std::sort(angles.begin(), angles.end());
            double gap = 2 * pi;
            for(std::size_t i = 0; i < num; ++i)
            {
                const double next = (i + 1 < num) ? angles[i + 1] : angles[0] + 2 * pi;
                gap = std::min(gap, next - angles[i]);
            }
            if(gap * r >= 2 * step)
                break;
            r = std::min(rMax, 2 * r);
        }

        // tie-breaker: direction of the far end, relative to the direction of the halfedge
        for(std::size_t i = 0; i < num; ++i)
        {
            const int hid = hids[i];
            const std::size_t n = edges_[hid / 2].pts.size();
            const Pt & p0 = pointOf(hid, 0);
            const Pt & pe = pointOf(hid, n - 1);
            const double fx = pe.x - p0.x, fy = pe.y - p0.y;
            double rel = std::atan2(fy, fx) - keys[i].angle;
            while(rel > pi)
                rel -= 2 * pi;
            while(rel <= -pi)
                rel += 2 * pi;
            keys[i].bend = (fx == 0 && fy == 0) ? 0 : rel;
        }
        std::sort(keys.begin(), keys.end());
        res.keys = keys;
        res.radius = usable ? r : 0;
        res.step = step;
        return res;
    }

    void applyOrder(const Around & a, int v)
    {
        rot_[v].clear();
        for(std::size_t k = 0; k < a.keys.size(); ++k)
        {
            rot_[v].push_back(a.keys[k].hid);
            posInRot_[a.keys[k].hid] = static_cast<int>(k);
        }
    }

    // Number of walks (the orbits of nextOf) among the halfedges of the edges which are not closed
    std::size_t countWalks() const
    {
        std::vector<char> seen(2 * edges_.size(), 0);
        std::size_t count = 0;
        for(std::size_t h0 = 0; h0 < 2 * edges_.size(); ++h0)
        {
            if(seen[h0] || startV_[h0 / 2] < 0)
                continue;
            ++count;
            int cur = static_cast<int>(h0);
            for(std::size_t guard = 0; guard <= 2 * edges_.size(); ++guard)
            {
                seen[cur] = 1;
                cur = nextOf(cur);
                if(cur == static_cast<int>(h0))
                    break;
            }
        }
        return count;
    }

    // Strokes drawn on top of each other between the same two vertices (a bundle) cannot be ordered
    // by their directions: they leave a vertex a degree or two from each other, which is less than the
    // noise, and when they cross each other somewhere the order found at one end is the opposite of
    // the one found at the other end. A bundle is a thin ribbon, though, and a ribbon has one order, seen
    // from one end, and the mirror image of it, seen from the other end. This order is decided once,
    // for the whole bundle, by the area between the strokes: the stroke which has the largest area on its
    // right (looking from the first vertex to the second one) is the rightmost one. Each stroke is then
    // placed in the same way at both ends, whatever the other bundles of the drawing do (several
    // bundles around the same face cannot be repaired one after the other: none of them improves the map
    // until all of them have been).
    //
    // A bundle is: at least two edges between the same two distinct vertices, whose directions are
    // too close to be ordered at both vertices, and which are consecutive around each vertex.
    struct Cluster
    {
        int v;
        std::vector<int> hids;      // halfedges which are too close to each other to be ordered
    };

    bool thinGap(const Around & a, std::size_t k) const
    {
        const double pi = 3.14159265358979323846;
        const std::size_t d = a.keys.size();
        double dd = std::fabs(a.keys[k].angle - a.keys[(k + 1) % d].angle);
        if(dd > pi)
            dd = 2 * pi - dd;
        return dd * a.radius < 3 * a.step;
    }

    // The halfedges are at consecutive positions around the vertex; returns the first of them
    bool consecutiveAround(const std::vector<int> & hids, std::size_t & first) const
    {
        if(hids.empty())
            return false;
        const int v = startOfHalfedge(hids[0]);
        const std::size_t d = rot_[v].size();
        std::vector<char> in(d, 0);
        for(std::size_t i = 0; i < hids.size(); ++i)
        {
            if(startOfHalfedge(hids[i]) != v || posInRot_[hids[i]] < 0)
                return false;
            in[posInRot_[hids[i]]] = 1;
        }
        if(hids.size() == d)
        {
            first = 0;
            return true;
        }
        std::size_t starts = 0;
        for(std::size_t k = 0; k < d; ++k)
        {
            if(in[k] && !in[(k + d - 1) % d])
            {
                ++starts;
                first = k;
            }
        }
        return starts == 1;
    }

    int startOfHalfedge(int hid) const
    {
        return (hid % 2 == 0) ? startV_[hid / 2] : endV_[hid / 2];
    }
    int endOfHalfedge(int hid) const
    {
        return (hid % 2 == 0) ? endV_[hid / 2] : startV_[hid / 2];
    }

    // Area between the stroke and the straight line from its first point to its last one; positive when the
    // stroke is on the right of that line
    double areaOfHalfedge(int hid) const
    {
        const std::size_t n = edges_[hid / 2].pts.size();
        double area = 0;
        for(std::size_t i = 0; i < n; ++i)
        {
            const Pt & p0 = pointOf(hid, i);
            const Pt & p1 = pointOf(hid, (i + 1) % n);
            area += p0.x * p1.y - p1.x * p0.y;
        }
        return 0.5 * area;
    }

    void orderBundles(std::vector<Around> & around, int numV)
    {
        // 1. the runs of halfedges which are too close to each other to be ordered by their directions
        std::vector<Cluster> clusters;
        std::vector<int> clusterOf(2 * edges_.size(), -1);
        for(int v = 0; v < numV; ++v)
        {
            const Around & a = around[v];
            const std::size_t d = a.keys.size();
            if(d < 2 || a.radius <= 0)
                continue;
            std::vector<char> thin(d, 0);
            std::size_t numThin = 0;
            for(std::size_t k = 0; k < d; ++k)
            {
                thin[k] = thinGap(a, k) ? 1 : 0;
                numThin += thin[k];
            }
            if(numThin == 0)
                continue;
            if(numThin == d)
            {
                Cluster c;
                c.v = v;
                for(std::size_t k = 0; k < d; ++k)
                    c.hids.push_back(a.keys[k].hid);
                for(std::size_t k = 0; k < c.hids.size(); ++k)
                    clusterOf[c.hids[k]] = static_cast<int>(clusters.size());
                clusters.push_back(c);
                continue;
            }
            std::size_t s = 0;                              // the gap before the key s is not thin
            while(thin[(s + d - 1) % d])
                ++s;
            for(std::size_t i = 0; i < d; )
            {
                std::size_t j = i;
                while(j + 1 < d && thin[(s + j) % d])
                    ++j;
                if(j > i)
                {
                    Cluster c;
                    c.v = v;
                    for(std::size_t t = i; t <= j; ++t)
                        c.hids.push_back(a.keys[(s + t) % d].hid);
                    for(std::size_t k = 0; k < c.hids.size(); ++k)
                        clusterOf[c.hids[k]] = static_cast<int>(clusters.size());
                    clusters.push_back(c);
                }
                i = j + 1;
            }
        }

        // 2. the bundles: the halfedges of a cluster which go to the same vertex, and come back in one
        //    cluster of that vertex
        for(std::size_t ci = 0; ci < clusters.size(); ++ci)
        {
            const Cluster & c = clusters[ci];
            const int u = c.v;
            std::map<int, std::vector<int> > byPartner;
            for(std::size_t i = 0; i < c.hids.size(); ++i)
                byPartner[endOfHalfedge(c.hids[i])].push_back(c.hids[i]);
            for(std::map<int, std::vector<int> >::const_iterator it = byPartner.begin(); it != byPartner.end(); ++it)
            {
                const int w = it->first;
                const std::vector<int> & hs = it->second;
                if(w <= u || hs.size() < 2)         // a loop, or a bundle which is done from its other end
                    continue;
                std::vector<int> back(hs.size());
                bool same = true;
                for(std::size_t i = 0; i < hs.size(); ++i)
                {
                    back[i] = hs[i] ^ 1;
                    if(clusterOf[back[i]] < 0 || clusterOf[back[i]] != clusterOf[back[0]])
                        same = false;
                }
                std::size_t firstU = 0, firstW = 0;
                if(!same || !consecutiveAround(hs, firstU) || !consecutiveAround(back, firstW))
                    continue;

                // the order, from the first vertex to the second one: the rightmost stroke first
                std::vector<std::pair<double, int> > byArea;
                for(std::size_t i = 0; i < hs.size(); ++i)
                    byArea.push_back(std::make_pair(-areaOfHalfedge(hs[i]), posInRot_[hs[i]]));
                std::sort(byArea.begin(), byArea.end());
                std::vector<int> orderU(hs.size()), orderW(hs.size());
                for(std::size_t i = 0; i < hs.size(); ++i)
                {
                    orderU[i] = rot_[u][byArea[i].second];
                    orderW[hs.size() - 1 - i] = orderU[i] ^ 1;
                }
                placeConsecutive(around[u], u, orderU, firstU);
                placeConsecutive(around[w], w, orderW, firstW);
            }
        }
    }

    // Put the halfedges, in this order, at the consecutive positions which start at `first` around the vertex
    void placeConsecutive(Around & a, int v, const std::vector<int> & order, std::size_t first)
    {
        std::vector<Key> ks;
        for(std::size_t i = 0; i < order.size(); ++i)
            ks.push_back(a.keys[posInRot_[order[i]]]);
        const std::size_t d = a.keys.size();
        for(std::size_t i = 0; i < ks.size(); ++i)
            a.keys[(first + i) % d] = ks[i];
        applyOrder(a, v);
    }

    // The order of the halfedges around the vertices is measured on polylines which are noisy. When
    // two of them leave a vertex in nearly the same direction (two strokes drawn on top of each
    // other between the same two vertices, for instance), the order found at one end can disagree with
    // the order found at the other end: the rotation system is then not the one of a planar map, the
    // walks around the faces merge, and whole faces are lost (a single pair of such strokes was enough
    // to lose the face which is next to them). A planar map with V vertices, E edges and C connected
    // components has exactly E - V + 2C walks (Euler's formula). If there are fewer, the order of the
    // halfedges which leave a vertex too close to each other is changed (neighbours exchanged) until
    // the count is the one of a planar map. One exchange is often not enough (two pairs of strokes on
    // top of each other, around the same face, must be changed together), so the exchanges are tried
    // alone, by two and by three, the closest directions first, and a set of exchanges is kept as soon
    // as it increases the number of walks.
    struct Candidate
    {
        int v;
        std::size_t k;
        double gap;
        bool operator<(const Candidate & o) const
        {
            if(gap != o.gap)
                return gap < o.gap;
            if(v != o.v)
                return v < o.v;
            return k < o.k;
        }
    };

    // Exchange the halfedges at the positions k and k + 1 (cyclically) around the vertex v
    void exchangeAround(std::vector<Around> & around, int v, std::size_t k)
    {
        Around & a = around[v];
        std::swap(a.keys[k], a.keys[(k + 1) % a.keys.size()]);
        applyOrder(a, v);
    }

    void repairRotation(std::vector<Around> & around, std::size_t numOpen, int numV, int numRoots)
    {
        if(numOpen == 0 || numV == 0)
            return;
        const std::size_t target = numOpen + 2 * static_cast<std::size_t>(numRoots) - static_cast<std::size_t>(numV);
        std::size_t walks = countWalks();
        if(walks >= target)
            return;

        const double pi = 3.14159265358979323846;
        const std::size_t maxEvaluations = 6000;
        std::size_t evaluations = 0;
        while(walks < target && evaluations < maxEvaluations)
        {
            std::vector<Candidate> candidates;
            for(int v = 0; v < numV; ++v)
            {
                const Around & a = around[v];
                const std::size_t deg = a.keys.size();
                if(deg < 3 || a.radius <= 0)
                    continue;
                for(std::size_t k = 0; k < deg; ++k)
                {
                    double d = std::fabs(a.keys[k].angle - a.keys[(k + 1) % deg].angle);
                    if(d > pi)
                        d = 2 * pi - d;
                    Candidate c;
                    c.v = v;
                    c.k = k;
                    c.gap = d * a.radius;                       // distance between the two, on the disk
                    if(c.gap < 3 * a.step)
                        candidates.push_back(c);
                }
            }
            std::sort(candidates.begin(), candidates.end());
            const std::size_t n = candidates.size();
            bool improved = false;
            for(std::size_t size = 1; size <= 3 && !improved && n >= size; ++size)
            {
                const std::size_t limit = (size == 1) ? n : (size == 2 ? std::min<std::size_t>(n, 40) : std::min<std::size_t>(n, 14));
                // all the subsets of `size` candidates among the first `limit`, in lexicographic order
                std::vector<std::size_t> pick(size);
                for(std::size_t i = 0; i < size; ++i)
                    pick[i] = i;
                while(true)
                {
                    if(evaluations >= maxEvaluations)
                        break;
                    ++evaluations;
                    for(std::size_t i = 0; i < size; ++i)
                        exchangeAround(around, candidates[pick[i]].v, candidates[pick[i]].k);
                    const std::size_t w = countWalks();
                    if(w > walks)
                    {
                        walks = w;
                        improved = true;
                        break;
                    }
                    for(std::size_t i = size; i-- > 0; )
                        exchangeAround(around, candidates[pick[i]].v, candidates[pick[i]].k);
                    // next subset
                    std::size_t i = size;
                    while(i > 0 && pick[i - 1] == limit - size + i - 1)
                        --i;
                    if(i == 0)
                        break;
                    ++pick[i - 1];
                    for(std::size_t j = i; j < size; ++j)
                        pick[j] = pick[j - 1] + 1;
                }
            }
            if(!improved)
                break;
        }
    }

    void build(const std::vector<PbEdge> & input)
    {
        numKept_ = 0;

        // 0. Valid edges, vertex numbering, scale of the drawing
        std::vector<PbEdge> valid;
        std::map<int, int> vertexIndex;
        double minx = 0, miny = 0, maxx = 0, maxy = 0;
        bool firstPoint = true;
        for(std::size_t i = 0; i < input.size(); ++i)
        {
            const PbEdge & e = input[i];
            PbEdge c;
            c.id = e.id;
            c.start = e.start;
            c.end = e.end;
            // a point which is not a number would spoil all the comparisons
            bool finite = true;
            for(std::size_t k = 0; k < e.pts.size(); ++k)
            {
                if(!detail::isFinite(e.pts[k].x) || !detail::isFinite(e.pts[k].y))
                    finite = false;
            }
            if(!finite)
                continue;
            // remove consecutive duplicates
            for(std::size_t k = 0; k < e.pts.size(); ++k)
            {
                if(!c.pts.empty() && c.pts.back().x == e.pts[k].x && c.pts.back().y == e.pts[k].y)
                    continue;
                c.pts.push_back(e.pts[k]);
            }
            if(e.isClosed())
            {
                c.start = -1;
                c.end = -1;
                // the sampling may repeat the first point at the end
                if(c.pts.size() > 1 && c.pts.front().x == c.pts.back().x && c.pts.front().y == c.pts.back().y)
                    c.pts.pop_back();
                if(c.pts.size() < 3)
                    continue;
            }
            else
            {
                // a single point is not an edge, unless it is a loop with a bend
                if(c.pts.size() < 2)
                    continue;
            }
            for(std::size_t k = 0; k < c.pts.size(); ++k)
            {
                const Pt & p = c.pts[k];
                if(firstPoint)
                {
                    minx = maxx = p.x;
                    miny = maxy = p.y;
                    firstPoint = false;
                }
                minx = std::min(minx, p.x);
                maxx = std::max(maxx, p.x);
                miny = std::min(miny, p.y);
                maxy = std::max(maxy, p.y);
            }
            valid.push_back(c);
        }
        const double scale = std::max(maxx - minx, maxy - miny);
        const double eps = 1e-9 * (scale > 0 ? scale : 1.0);

        std::vector<int> a(valid.size(), -1), b(valid.size(), -1);
        for(std::size_t i = 0; i < valid.size(); ++i)
        {
            if(valid[i].isClosed())
                continue;
            std::map<int, int>::iterator it = vertexIndex.find(valid[i].start);
            if(it == vertexIndex.end())
                it = vertexIndex.insert(std::make_pair(valid[i].start, static_cast<int>(vertexIndex.size()))).first;
            a[i] = it->second;
            it = vertexIndex.find(valid[i].end);
            if(it == vertexIndex.end())
                it = vertexIndex.insert(std::make_pair(valid[i].end, static_cast<int>(vertexIndex.size()))).first;
            b[i] = it->second;
        }
        const int nv = static_cast<int>(vertexIndex.size());

        // 1. Bridges (iterative lowlink search; loops can not be bridges)
        std::vector<char> isBridge(valid.size(), 0);
        {
            std::vector< std::vector< std::pair<int, int> > > adj(nv);   // (edge, other end)
            for(std::size_t i = 0; i < valid.size(); ++i)
            {
                if(valid[i].isClosed() || a[i] == b[i])
                    continue;
                adj[a[i]].push_back(std::make_pair(static_cast<int>(i), b[i]));
                adj[b[i]].push_back(std::make_pair(static_cast<int>(i), a[i]));
            }
            std::vector<int> disc(nv, -1), low(nv, 0);
            struct Frame { int v; int parentEdge; std::size_t next; };
            int timer = 0;
            for(int root = 0; root < nv; ++root)
            {
                if(disc[root] >= 0)
                    continue;
                std::vector<Frame> stack;
                Frame f0 = { root, -1, 0 };
                stack.push_back(f0);
                disc[root] = low[root] = timer++;
                while(!stack.empty())
                {
                    const std::size_t top = stack.size() - 1;
                    const int v = stack[top].v;
                    if(stack[top].next < adj[v].size())
                    {
                        const std::pair<int, int> pr = adj[v][stack[top].next++];
                        if(pr.first == stack[top].parentEdge)
                            continue;
                        const int w = pr.second;
                        if(disc[w] < 0)
                        {
                            disc[w] = low[w] = timer++;
                            Frame f = { w, pr.first, 0 };
                            stack.push_back(f);
                        }
                        else
                        {
                            low[v] = std::min(low[v], disc[w]);
                        }
                    }
                    else
                    {
                        const int parentEdge = stack[top].parentEdge;
                        stack.pop_back();
                        if(!stack.empty())
                        {
                            const int u = stack.back().v;
                            low[u] = std::min(low[u], low[v]);
                            if(low[v] > disc[u])
                                isBridge[parentEdge] = 1;
                        }
                    }
                }
            }
        }

        // 2. Edges kept; vertices which are left
        std::vector<int> newIndex(nv, -1);
        for(std::size_t i = 0; i < valid.size(); ++i)
        {
            if(isBridge[i])
                continue;
            edges_.push_back(valid[i]);
            if(valid[i].isClosed())
            {
                startV_.push_back(-1);
                endV_.push_back(-1);
            }
            else
            {
                int ends[2] = { a[i], b[i] };
                int mapped[2];
                for(int k = 0; k < 2; ++k)
                {
                    if(newIndex[ends[k]] < 0)
                        newIndex[ends[k]] = static_cast<int>(rot_.size()), rot_.push_back(std::vector<int>());
                    mapped[k] = newIndex[ends[k]];
                }
                startV_.push_back(mapped[0]);
                endV_.push_back(mapped[1]);
            }
        }
        numKept_ = edges_.size();
        const int numV = static_cast<int>(rot_.size());

        // 3. Connected components
        std::vector<int> parent(numV);
        for(int v = 0; v < numV; ++v)
            parent[v] = v;
        for(std::size_t e = 0; e < edges_.size(); ++e)
        {
            if(startV_[e] < 0)
                continue;
            const int ra = findRoot(parent, startV_[e]);
            const int rb = findRoot(parent, endV_[e]);
            if(ra != rb)
                parent[ra] = rb;
        }
        // component ids: the vertices' roots, then one per closed edge
        std::vector<int> compOfEdge(edges_.size(), -1);
        int numComp = numV;
        for(std::size_t e = 0; e < edges_.size(); ++e)
            compOfEdge[e] = (startV_[e] < 0) ? numComp++ : findRoot(parent, startV_[e]);

        // 4. Rotation system: halfedges around each vertex, by increasing angle
        std::vector< std::vector<int> > leaving(numV);
        std::size_t numOpen = 0;
        for(std::size_t e = 0; e < edges_.size(); ++e)
        {
            if(startV_[e] < 0)
                continue;
            ++numOpen;
            leaving[startV_[e]].push_back(hidOf(static_cast<int>(e), true));
            leaving[endV_[e]].push_back(hidOf(static_cast<int>(e), false));
        }
        posInRot_.assign(2 * edges_.size(), -1);
        std::vector<Around> around(numV);
        for(int v = 0; v < numV; ++v)
        {
            around[v] = orderAround(leaving[v], scale, eps);
            applyOrder(around[v], v);
        }
        int numRoots = 0;
        for(int v = 0; v < numV; ++v)
        {
            if(findRoot(parent, v) == v)
                ++numRoots;
        }
        orderBundles(around, numV);
        repairRotation(around, numOpen, numV, numRoots);

        // 5. Walks
        std::vector<char> visited(2 * edges_.size(), 0);
        for(std::size_t h0 = 0; h0 < 2 * edges_.size(); ++h0)
        {
            if(visited[h0])
                continue;
            Orbit o;
            int cur = static_cast<int>(h0);
            for(std::size_t guard = 0; guard <= 2 * edges_.size(); ++guard)
            {
                visited[cur] = 1;
                o.hids.push_back(cur);
                cur = nextOf(cur);
                if(cur == static_cast<int>(h0))
                    break;
            }
            o.comp = compOfEdge[h0 / 2];
            for(std::size_t i = 0; i < o.hids.size(); ++i)
            {
                const int hid = o.hids[i];
                const std::size_t n = edges_[hid / 2].pts.size();
                // all the points but the last one (which is the first one of the next halfedge),
                // unless it is a closed edge, which has no repeated point
                const std::size_t count = (startV_[hid / 2] < 0) ? n : n - 1;
                for(std::size_t k = 0; k < count; ++k)
                    o.poly.push_back(pointOf(hid, k));
            }
            double area = 0;
            const std::size_t np = o.poly.size();
            for(std::size_t i = 0; i < np; ++i)
            {
                const Pt & p0 = o.poly[i];
                const Pt & p1 = o.poly[(i + 1) % np];
                area += p0.x * p1.y - p1.x * p0.y;
            }
            o.area = 0.5 * area;
            if(!o.poly.empty())
            {
                o.minx = o.maxx = o.poly[0].x;
                o.miny = o.maxy = o.poly[0].y;
                for(std::size_t i = 1; i < np; ++i)
                {
                    o.minx = std::min(o.minx, o.poly[i].x);
                    o.maxx = std::max(o.maxx, o.poly[i].x);
                    o.miny = std::min(o.miny, o.poly[i].y);
                    o.maxy = std::max(o.maxy, o.poly[i].y);
                }
                o.probe = o.poly[0];
                // a point of the walk which is far from the corners: the middle of the first segment
                if(np > 1)
                    o.probe = Pt(0.5 * (o.poly[0].x + o.poly[1].x), 0.5 * (o.poly[0].y + o.poly[1].y));
            }
            orbits_.push_back(o);
        }

        // 6. The outer walk of each component is the one with the smallest signed area;
        //    the other ones (with some area) are faces
        outerOf_.assign(numComp, -1);
        for(std::size_t k = 0; k < orbits_.size(); ++k)
        {
            const int c = orbits_[k].comp;
            if(outerOf_[c] < 0 || orbits_[k].area < orbits_[outerOf_[c]].area)
                outerOf_[c] = static_cast<int>(k);
        }
        const double minArea = 1e-12 * (scale > 0 ? scale * scale : 1.0);
        for(std::size_t k = 0; k < orbits_.size(); ++k)
        {
            if(outerOf_[orbits_[k].comp] == static_cast<int>(k))
                continue;
            if(orbits_[k].area > minArea)
                inner_.push_back(static_cast<int>(k));
        }
        std::sort(inner_.begin(), inner_.end(), AreaLess(orbits_));
    }

    struct AreaLess
    {
        const std::vector<Orbit> & o;
        explicit AreaLess(const std::vector<Orbit> & orbits) : o(orbits) {}
        bool operator()(int x, int y) const
        {
            if(o[x].area != o[y].area)
                return o[x].area < o[y].area;
            return x < y;
        }
    };
};

} // namespace IFExt
} // namespace VectorAnimationComplex
// PURE_END

// ===========================================================================
//   Glue with the VAC classes (everything below uses the public API of VPaint,
//   except for KeyFace::cycles_, see PrivateMember)
// ===========================================================================

namespace VectorAnimationComplex
{
namespace IFExt
{

namespace
{

// --------------------------- Private member access -------------------------
//
// KeyFace::cycles_ is private and has no getter. Explicit template
// instantiation is not subject to access checks (C++ standard, [temp.spec]),
// which gives us a way to read it without editing KeyFace.h.

template<typename Tag, typename Tag::type Member>
struct PrivateMember
{
    friend typename Tag::type ifextAccess(Tag) { return Member; }
};

struct KeyFaceCyclesTag
{
    typedef QList<Cycle> KeyFace::*type;
    friend type ifextAccess(KeyFaceCyclesTag);
};

template struct PrivateMember<KeyFaceCyclesTag, &KeyFace::cycles_>;

QList<Cycle> cyclesOf(KeyFace * face)
{
    return face->*ifextAccess(KeyFaceCyclesTag());
}

// VAC::zOrdering_ (the stacking order of the cells, drawn from first to last) can only be
// read through VAC::zOrdering(): the depth of the faces needs to change it.
struct VacZOrderingTag
{
    typedef ZOrderedCells VAC::*type;
    friend type ifextAccess(VacZOrderingTag);
};

template struct PrivateMember<VacZOrderingTag, &VAC::zOrdering_>;

ZOrderedCells & zOrderingOf(VAC * vac)
{
    return vac->*ifextAccess(VacZOrderingTag());
}

// VAC::keyframe_(InbetweenFace *, Time) (private) cuts an inbetween face in two by a keyframe at
// the given time, as the command "Keyframe" of VPaint does: a hole which only lives during a part
// of the life of an inbetween face needs it (the public VAC::keyframeSelection() does the same, but
// only at the current time, for the selected cells). `keyframe_` is overloaded: the type of the
// member pointer below selects the version for inbetween faces.
struct VacKeyframeFaceTag
{
    typedef KeyFace * (VAC::*type)(InbetweenFace *, Time);
    friend type ifextAccess(VacKeyframeFaceTag);
};

template struct PrivateMember<VacKeyframeFaceTag, &VAC::keyframe_>;

// Replaces the face by three cells: the face before the time, a key face at that time and the
// face after it (the face given does not exist anymore). Returns the key face.
KeyFace * cutFace(VAC * vac, InbetweenFace * face, const Time & time)
{
    return (vac->*ifextAccess(VacKeyframeFaceTag()))(face, time);
}

void showMessage(const QString & message)
{
    QMessageBox::information(0, QObject::tr("Inbetween selection"), message);
}

// --------------------- Conversion VAC cells -> plain data ------------------

Cyc toMatchingCycle(const Cycle & cycle)
{
    Cyc res;
    switch(cycle.type())
    {
    case Cycle::SingleVertex:
    {
        res.kind = VertexCycle;
        res.vertex = cycle.singleVertex()->id();
        break;
    }
    case Cycle::ClosedHalfedge:
    {
        res.kind = ClosedEdgeCycle;
        KeyHalfedge h = cycle.closedHalfedge();
        res.halves.push_back(Half(h.edge->id(), h.side));
        break;
    }
    case Cycle::OpenHalfedgeList:
    {
        res.kind = EdgeListCycle;
        for(int i=0; i<cycle.size(); ++i)
        {
            KeyHalfedge h = cycle[i];
            res.halves.push_back(Half(h.edge->id(), h.side));
            res.startVertices.push_back(h.startVertex()->id());
        }
        break;
    }
    case Cycle::Invalid:
        break;
    }
    return res;
}

void fillMatchingPath(const Path & path, std::vector<Half> & halves, int & vertex)
{
    halves.clear();
    vertex = -1;
    if(path.type() == Path::SingleVertex)
    {
        vertex = path.singleVertex()->id();
    }
    else
    {
        for(int i=0; i<path.size(); ++i)
        {
            KeyHalfedge h = path[i];
            halves.push_back(Half(h.edge->id(), h.side));
        }
    }
}

VertexChain toMatchingChain(const AnimatedVertex & animatedVertex)
{
    VertexChain res;
    for(int i=0; i<animatedVertex.size(); ++i)
        res.push_back(animatedVertex[i]->id());
    return res;
}

// ------------------------ Creation of animated cycles ----------------------

// Create a node pointing to itself, i.e., an animated cycle which is a single
// inbetween closed edge, or a single inbetween vertex (Steiner cycle).
AnimatedCycleNode * createSelfLoopNode(Cell * cell, bool side)
{
    AnimatedCycleNode * node = new AnimatedCycleNode(cell);
    node->setSide(side);
    node->setPrevious(node);
    node->setNext(node);
    node->setBefore(0);
    node->setAfter(0);
    return node;
}

// Self-looping nodes linked in time: an animated cycle which is a chain
// inbetween closed edge - key cell - inbetween closed edge - ..., or inbetween
// vertex - key vertex - inbetween vertex - ... The lists are in the order in
// which the cells are met when going away from the face; 'reversed' tells that
// this is the opposite of the time order.
AnimatedCycleNode * createSelfLoopChain(QList<Cell*> cells, QList<bool> sides, bool reversed)
{
    if(cells.isEmpty() || cells.size() != sides.size())
        return 0;
    if(reversed)
    {
        std::reverse(cells.begin(), cells.end());
        std::reverse(sides.begin(), sides.end());
    }
    QList<AnimatedCycleNode*> nodes;
    for(int i=0; i<cells.size(); ++i)
        nodes << createSelfLoopNode(cells[i], sides[i]);
    for(int i=0; i<nodes.size(); ++i)
    {
        nodes[i]->setBefore(i > 0 ? nodes[i-1] : 0);
        nodes[i]->setAfter(i+1 < nodes.size() ? nodes[i+1] : 0);
    }
    return nodes.first();
}

// ------------------- Existing inbetween cells around a face ----------------

// What goes from the face to the other frame in place of one inbetween edge:
// a chain of inbetween edges if the edge has been keyframed at intermediate
// times (see composeChains()). Links are listed from the face to the other
// frame; rel[k] tells whether link k is traversed in the same direction as link 0.
struct EdgeChain
{
    QList<InbetweenEdge*> links;
    QList<bool> rel;
};

struct Gathered
{
    Input input;                              // the (composed) cells as plain data
    QList<EdgeChain> openEdges;               // same indices as input.openEdges
    QList<EdgeChain> closedEdges;             // same indices as input.closedEdges
    QList< QList<InbetweenVertex*> > vertexLinks;   // same indices as input.vertexLinks
    // For the layered rings ("Layered rings" above): the cells of input.rawEdges and input.rawVertices (same
    // indices), and the key edges of their paths, by id. Empty if the face is the later one.
    QList<InbetweenEdge*> layeredEdges;
    QList<InbetweenVertex*> layeredVertices;
    // For the staged cycles: the cells of input.rawClosed (same indices), and the key vertices of the key cycles
    // at which the stages meet, by id
    QList<InbetweenEdge*> layeredClosed;
    QMap<int, KeyVertex*> keyVertices;
    QMap<int, KeyEdge*> keyEdges;
    bool reversed;                            // the face is later in time than the other frame
    bool truncated;                           // too many chains: some have been ignored
    Gathered() : reversed(false), truncated(false) {}
};

// Index of a frame in the list of the frames met (-1 if absent)
int rankOf(const QList<Time> & ranks, const Time & t)
{
    for(int i=0; i<ranks.size(); ++i)
    {
        if(ranks[i] == t)
            return i;
    }
    return -1;
}

// Key cells at the far end of an inbetween cell, to go on exploring from there
void addFarCells(InbetweenEdge * ie, bool reversed, QList<Cell*> & out)
{
    if(ie->isClosed())
    {
        const Cycle c = reversed ? ie->beforeCycle() : ie->afterCycle();
        if(c.type() == Cycle::SingleVertex)
        {
            out << c.singleVertex();
        }
        else if(c.type() == Cycle::ClosedHalfedge)
        {
            out << c.closedHalfedge().edge;
        }
        else if(c.type() == Cycle::OpenHalfedgeList)
        {
            for(int i=0; i<c.size(); ++i)
                out << c[i].edge;
        }
    }
    else
    {
        const Path p = reversed ? ie->beforePath() : ie->afterPath();
        if(p.type() == Path::OpenHalfedgeList)
        {
            for(int i=0; i<p.size(); ++i)
                out << p[i].edge;
        }
        else if(p.type() == Path::SingleVertex)
        {
            // an edge which ends on a key vertex (the face is reduced to a point there): the search goes on from
            // the vertex, along the inbetween vertex which leaves it and the inbetween edges which grow from it
            out << p.singleVertex();
        }
    }
}

// The cells found, as plain data (what composeChains() works on), and the cells themselves
// in the same order
struct RawCells
{
    std::vector<OpenEdge> open;
    QList<InbetweenEdge*> openCells;
    std::vector<ClosedEdge> closed;
    QList<InbetweenEdge*> closedCells;
    std::vector<VertexLink> vertices;
    QList<InbetweenVertex*> vertexCells;
};

// `ranks` lists the frames in the order of the search: by increasing time, or by decreasing time
// if `reversed` (the inbetween cells are then seen from their end to their beginning)
void makeRawCells(const QList<InbetweenEdge*> & edges, const QList<InbetweenVertex*> & vertices,
                  const QList<Time> & ranks, bool reversed, RawCells & raw)
{
    foreach(InbetweenEdge * ie, edges)
    {
        const int nearRank = rankOf(ranks, reversed ? ie->afterTime() : ie->beforeTime());
        const int farRank = rankOf(ranks, reversed ? ie->beforeTime() : ie->afterTime());
        if(ie->isClosed())
        {
            ClosedEdge ce;
            ce.id = ie->id();
            ce.before = toMatchingCycle(reversed ? ie->afterCycle() : ie->beforeCycle());
            ce.after = toMatchingCycle(reversed ? ie->beforeCycle() : ie->afterCycle());
            ce.nearRank = nearRank;
            ce.farRank = farRank;
            raw.closed.push_back(ce);
            raw.closedCells << ie;
        }
        else
        {
            OpenEdge oe;
            oe.id = ie->id();
            fillMatchingPath(reversed ? ie->afterPath() : ie->beforePath(), oe.before, oe.beforeVertex);
            fillMatchingPath(reversed ? ie->beforePath() : ie->afterPath(), oe.after, oe.afterVertex);
            oe.start = toMatchingChain(ie->startAnimatedVertex());
            oe.end = toMatchingChain(ie->endAnimatedVertex());
            if(reversed)
            {
                // animated vertices are in time order: put them in the order of the search
                std::reverse(oe.start.begin(), oe.start.end());
                std::reverse(oe.end.begin(), oe.end.end());
            }
            oe.nearRank = nearRank;
            oe.farRank = farRank;
            raw.open.push_back(oe);
            raw.openCells << ie;
        }
    }
    foreach(InbetweenVertex * iv, vertices)
    {
        KeyVertex * kvBefore = iv->beforeVertex();
        KeyVertex * kvAfter = iv->afterVertex();
        const int idBefore = kvBefore->id();
        const int idAfter = kvAfter->id();
        VertexLink vl;
        vl.id = iv->id();
        vl.beforeVertex = reversed ? idAfter : idBefore;
        vl.afterVertex = reversed ? idBefore : idAfter;
        vl.nearRank = rankOf(ranks, reversed ? iv->afterTime() : iv->beforeTime());
        vl.farRank = rankOf(ranks, reversed ? iv->beforeTime() : iv->afterTime());
        raw.vertices.push_back(vl);
        raw.vertexCells << iv;
    }
}

// Chains of cells going from rank 0 to `lastRank`, through the intermediate keyframes
void composeGathered(const RawCells & raw, int lastRank, Gathered & g)
{
    const Composed composed = composeChains(raw.open, raw.closed, raw.vertices, lastRank);
    g.truncated = composed.truncated;
    g.input.openEdges = composed.openEdges;
    g.input.closedEdges = composed.closedEdges;
    g.input.vertexLinks = composed.vertexLinks;
    for(std::size_t i=0; i<composed.openChains.size(); ++i)
    {
        EdgeChain c;
        for(std::size_t k=0; k<composed.openChains[i].size(); ++k)
        {
            c.links << raw.openCells[composed.openChains[i][k].index];
            c.rel << composed.openChains[i][k].rel;
        }
        g.openEdges << c;
    }
    for(std::size_t i=0; i<composed.closedChains.size(); ++i)
    {
        EdgeChain c;
        for(std::size_t k=0; k<composed.closedChains[i].size(); ++k)
        {
            c.links << raw.closedCells[composed.closedChains[i][k].index];
            c.rel << composed.closedChains[i][k].rel;
        }
        g.closedEdges << c;
    }
    for(std::size_t i=0; i<composed.vertexChains.size(); ++i)
    {
        QList<InbetweenVertex*> c;
        for(std::size_t k=0; k<composed.vertexChains[i].size(); ++k)
            c << raw.vertexCells[composed.vertexChains[i][k].index];
        g.vertexLinks << c;
    }
}

// The inbetween cells as they are (not chained through the intermediate keyframes), for the layered rings and
// the staged cycles (see "Layered rings" above): the open edges, with the inbetween vertices of their animated
// vertices, the closed edges, and all the inbetween vertices found (those which are alone make the stages of a face
// which is reduced to a point). The ranks are the frames at which something happens, from the face to the other
// frame: the keyframes of the cells, and the frames at which an animated vertex goes through a key vertex (not
// necessarily the same ones). Only for a face which is the earlier one: these plans need the inbetween cells in
// the order of time.
void gatherLayered(const QList<InbetweenEdge*> & edges, const QList<InbetweenVertex*> & allVertices,
                   const Time & faceTime, const Time & otherTime, Gathered & g)
{
    QList<InbetweenEdge*> open;
    QList<InbetweenEdge*> all;
    QMap<int, InbetweenVertex*> cellsById;
    foreach(InbetweenEdge * ie, edges)
    {
        all << ie;
        if(ie->isClosed())
            continue;
        open << ie;
        const AnimatedVertex start = ie->startAnimatedVertex();
        for(int i=0; i<start.size(); ++i)
            cellsById[start[i]->id()] = start[i];
        const AnimatedVertex end = ie->endAnimatedVertex();
        for(int i=0; i<end.size(); ++i)
            cellsById[end[i]->id()] = end[i];
    }
    foreach(InbetweenVertex * iv, allVertices)
        cellsById[iv->id()] = iv;
    if(all.isEmpty() && cellsById.isEmpty())
        return;

    QList<Time> times;
    times << faceTime << otherTime;
    foreach(InbetweenEdge * ie, all)
        times << ie->beforeTime() << ie->afterTime();
    foreach(InbetweenVertex * iv, cellsById)
    {
        // (a vertex which lives outside of the two frames cannot be a vertex of the boundary of the face)
        if(!(iv->beforeTime() < faceTime) && !(iv->afterTime() > otherTime))
            times << iv->beforeTime() << iv->afterTime();
    }
    std::sort(times.begin(), times.end(), [](const Time & a, const Time & b) { return a < b; });
    QList<Time> ranks;
    foreach(const Time & t, times)
    {
        if(ranks.isEmpty() || !(ranks.last() == t))
            ranks << t;
    }

    QList<InbetweenVertex*> vertices;
    foreach(InbetweenVertex * iv, cellsById)
        vertices << iv;
    RawCells raw;
    makeRawCells(all, vertices, ranks, false, raw);
    for(std::size_t k=0; k<raw.vertices.size(); ++k)
    {
        VertexLink & v = raw.vertices[k];
        if(v.nearRank < 0 || v.farRank <= v.nearRank)
            v.nearRank = v.farRank = -1;   // unusable
    }

    g.input.rawEdges = raw.open;
    g.input.rawClosed = raw.closed;
    g.input.rawVertices = raw.vertices;
    g.input.lastRank = rankOf(ranks, otherTime);
    g.layeredEdges = raw.openCells;
    g.layeredClosed = raw.closedCells;
    g.layeredVertices = raw.vertexCells;

    // The key cells which the nodes of the plans are made of
    foreach(InbetweenVertex * iv, vertices)
    {
        g.keyVertices[iv->beforeVertex()->id()] = iv->beforeVertex();
        g.keyVertices[iv->afterVertex()->id()] = iv->afterVertex();
    }
    foreach(InbetweenEdge * ie, open)
    {
        const Path paths[2] = { ie->beforePath(), ie->afterPath() };
        for(int k=0; k<2; ++k)
        {
            if(paths[k].type() == Path::SingleVertex)
            {
                g.keyVertices[paths[k].singleVertex()->id()] = paths[k].singleVertex();
                continue;
            }
            if(paths[k].type() != Path::OpenHalfedgeList)
                continue;
            for(int i=0; i<paths[k].size(); ++i)
                g.keyEdges[paths[k][i].edge->id()] = paths[k][i].edge;
        }
    }
    foreach(InbetweenEdge * ie, raw.closedCells)
    {
        const Cycle cycles[2] = { ie->beforeCycle(), ie->afterCycle() };
        for(int k=0; k<2; ++k)
        {
            if(cycles[k].type() == Cycle::SingleVertex)
            {
                g.keyVertices[cycles[k].singleVertex()->id()] = cycles[k].singleVertex();
            }
            else if(cycles[k].type() == Cycle::ClosedHalfedge)
            {
                g.keyEdges[cycles[k].closedHalfedge().edge->id()] = cycles[k].closedHalfedge().edge;
            }
            else if(cycles[k].type() == Cycle::OpenHalfedgeList)
            {
                for(int i=0; i<cycles[k].size(); ++i)
                    g.keyEdges[cycles[k][i].edge->id()] = cycles[k][i].edge;
            }
        }
    }

    // The ends of those key edges: where an edge of a ring grows from / ends on a key vertex at an intermediate
    // frame, the key vertex has to be the one between the key edges around it
    foreach(KeyEdge * e, g.keyEdges)
    {
        if(e->isClosed() || !e->startVertex() || !e->endVertex())
            g.input.keyEdgeEnds[e->id()] = std::make_pair(-1, -1);
        else
            g.input.keyEdgeEnds[e->id()] = std::make_pair(e->startVertex()->id(), e->endVertex()->id());
    }
}

// Gather the inbetween vertices and edges which go from the boundary of 'face'
// to the frame 'otherTime', directly or through intermediate keyframes (the
// latter are explored breadth-first from the boundary of the face). The data is
// stored with the face as the "first" end: if the face is actually the last one
// in time (faceIsFirst == false), the temporal direction of all inbetween cells is
// reversed, so that the same search algorithm applies to both situations.
void gatherInbetweens(const QList<KeyFace*> & faces, const QList<KeyCell*> & cells, const Time & otherTime,
                      bool faceIsFirst, Gathered & g)
{
    const bool reversed = !faceIsFirst;
    g.reversed = reversed;
    const Time faceTime = !faces.isEmpty() ? faces[0]->time() : cells[0]->time();

    // 1. Explore (QMap iterates by increasing key, which makes the result deterministic)
    QMap<int, InbetweenEdge*> edgesById;
    QMap<int, InbetweenVertex*> verticesById;
    QSet<Cell*> expanded;
    QList<Cell*> queue;
    {
        QMap<int, Cell*> boundary;
        foreach(KeyFace * face, faces)
        {
            foreach(Cell * c, face->spatialBoundary())
                boundary[c->id()] = c;
        }
        // the vertices and edges of the group start the search too (and the vertices of the edges)
        foreach(KeyCell * k, cells)
        {
            boundary[k->id()] = k;
            foreach(Cell * c, k->spatialBoundary())
                boundary[c->id()] = c;
        }
        foreach(Cell * c, boundary)
            queue << c;
    }
    while(!queue.isEmpty())
    {
        Cell * cell = queue.takeFirst();
        if(expanded.contains(cell))
            continue;
        expanded << cell;

        QMap<int, Cell*> star;
        foreach(Cell * c, (faceIsFirst ? cell->temporalStarAfter() : cell->temporalStarBefore()))
            star[c->id()] = c;
        foreach(Cell * c, star)
        {
            if(InbetweenEdge * ie = c->toInbetweenEdge())
            {
                const Time farTime = faceIsFirst ? ie->afterTime() : ie->beforeTime();
                if(faceIsFirst ? (farTime > otherTime) : (farTime < otherTime))
                    continue;   // goes beyond the other frame
                if(edgesById.contains(ie->id()))
                    continue;
                edgesById[ie->id()] = ie;
                if(!(farTime == otherTime))
                    addFarCells(ie, reversed, queue);
            }
            else if(InbetweenVertex * iv = c->toInbetweenVertex())
            {
                const Time farTime = faceIsFirst ? iv->afterTime() : iv->beforeTime();
                if(faceIsFirst ? (farTime > otherTime) : (farTime < otherTime))
                    continue;
                if(verticesById.contains(iv->id()))
                    continue;
                verticesById[iv->id()] = iv;
                if(!(farTime == otherTime))
                    queue << (reversed ? iv->beforeVertex() : iv->afterVertex());
            }
        }
    }

    // 2. Ranks of the frames met, from the face to the other frame
    QList<Time> times;
    times << faceTime << otherTime;
    foreach(InbetweenEdge * ie, edgesById)
        times << ie->beforeTime() << ie->afterTime();
    foreach(InbetweenVertex * iv, verticesById)
        times << iv->beforeTime() << iv->afterTime();
    if(faceIsFirst)
        std::sort(times.begin(), times.end(), [](const Time & a, const Time & b) { return a < b; });
    else
        std::sort(times.begin(), times.end(), [](const Time & a, const Time & b) { return a > b; });
    QList<Time> ranks;
    foreach(const Time & t, times)
    {
        if(ranks.isEmpty() || !(ranks.last() == t))
            ranks << t;
    }
    // (linear search: there are few frames)
    const int lastRank = rankOf(ranks, otherTime);

    // 3. Plain data, and 4. chains
    QList<InbetweenEdge*> edgeList;
    foreach(InbetweenEdge * ie, edgesById)
        edgeList << ie;
    QList<InbetweenVertex*> vertexList;
    foreach(InbetweenVertex * iv, verticesById)
        vertexList << iv;
    RawCells raw;
    makeRawCells(edgeList, vertexList, ranks, reversed, raw);
    composeGathered(raw, lastRank, g);

    // 5. The same edges as they are, for the layered rings
    if(!reversed)
        gatherLayered(edgeList, vertexList, faceTime, otherTime, g);
}

void gatherInbetweens(const QList<KeyFace*> & faces, const Time & otherTime, bool faceIsFirst, Gathered & g)
{
    gatherInbetweens(faces, QList<KeyCell*>(), otherTime, faceIsFirst, g);
}

void gatherInbetweens(KeyFace * face, const Time & otherTime, bool faceIsFirst, Gathered & g)
{
    QList<KeyFace*> faces;
    faces << face;
    gatherInbetweens(faces, otherTime, faceIsFirst, g);
}

// ---------------------- Nodes of the animated cycles ------------------------
//
// An animated cycle is a grid of nodes (cf. AnimatedCycle.h): around the cycle,
// inbetween edges alternate with the "columns" of the vertices between them;
// in time, a column is a chain made of inbetween vertices and the key vertices
// between them, and a chain of edge nodes is made of inbetween edges and the key
// edges between them. The pointers are set as AnimatedCycle::replaceInbetweenVertex()
// and replaceInbetweenEdge() do when a keyframe is inserted:
//
//   - an inbetween vertex or key vertex has, as next/previous, the edge node
//     (of the chain after/before it) which lives at the same time(s);
//   - an inbetween edge has, as next, the FIRST node of the next column
//     living at some time of the edge, and, as previous, the LAST node of the
//     previous column living at some time of the edge (the walk from there, by
//     after()/before(), finds the node living at any given time);
//   - a key edge has, as next/previous, the key vertices at its own time.

struct TNode
{
    AnimatedCycleNode * node;   // the node which takes part in the chain in time (the first one of 'path')
    AnimatedCycleNode * last;   // the last node of 'path' (== node unless a key cell is a path of several edges)
    Time lo;    // time span (lo == hi for a key cell)
    Time hi;
    bool key;
    // A key edge which has been split by key vertices: the nodes g1 v1 g2 ... gn which replace one node,
    // in the order of the traversal of the cycle (like in AnimatedCycle::replaceEdges())
    QList<AnimatedCycleNode*> path;
    TNode() : node(0), last(0), key(false) {}
};
typedef QList<TNode> TChain;

bool makeTNode(Cell * cell, bool side, TNode & out)
{
    out = TNode();
    if(!cell)
        return false;
    if(KeyCell * k = cell->toKeyCell())
    {
        out.lo = k->time();
        out.hi = k->time();
        out.key = true;
    }
    else if(InbetweenCell * c = cell->toInbetweenCell())
    {
        out.lo = c->beforeTime();
        out.hi = c->afterTime();
    }
    else
    {
        return false;
    }
    out.node = new AnimatedCycleNode(cell);
    out.node->setSide(side);
    out.last = out.node;
    out.path << out.node;
    return true;
}

// Does the (inbetween) edge node e live at some time at which the vertex node v lives?
bool overlaps(const TNode & e, const TNode & v)
{
    if(v.key)
        return e.lo < v.lo && v.lo < e.hi;
    const Time lo = (e.lo > v.lo) ? e.lo : v.lo;
    const Time hi = (e.hi < v.hi) ? e.hi : v.hi;
    return lo < hi;
}

// Does the edge node e live during the whole life of the vertex node v?
bool containsNode(const TNode & e, const TNode & v)
{
    if(e.key)
        return v.key && v.lo == e.lo;
    if(v.key)
        return e.lo < v.lo && v.lo < e.hi;
    return e.lo <= v.lo && v.hi <= e.hi;
}

AnimatedCycleNode * findKeyNode(const TChain & chain, const Time & time)
{
    foreach(const TNode & t, chain)
    {
        if(t.key && t.lo == time)
            return t.node;
    }
    return 0;
}

AnimatedCycleNode * firstOverlapping(const TChain & chain, const TNode & e)
{
    foreach(const TNode & t, chain)
    {
        if(overlaps(e, t))
            return t.node;
    }
    return 0;
}

AnimatedCycleNode * lastOverlapping(const TChain & chain, const TNode & e)
{
    for(int i=chain.size()-1; i>=0; --i)
    {
        if(overlaps(e, chain[i]))
            return chain[i].node;
    }
    return 0;
}

// The edge node which has v as its start vertex (the first node of a path of key edges) or as its
// end vertex (the last node of such a path)
AnimatedCycleNode * findContaining(const TChain & edges, const TNode & v, bool wantLast = false)
{
    foreach(const TNode & t, edges)
    {
        if(containsNode(t, v))
            return wantLast ? t.last : t.node;
    }
    return 0;
}

// As AnimatedCycle::replaceEdges(): when a key edge is replaced by a path of n key edges, all the new
// nodes have the before and after nodes of the old one, the node before it points (as after) to the
// first one, and the node after it points (as before) to the last one. Hence, for every node of the
// chain: before = the LAST node of the previous element, after = the FIRST node of the next element.
void linkInTime(const TChain & chain)
{
    for(int i=0; i<chain.size(); ++i)
    {
        AnimatedCycleNode * before = (i > 0) ? chain[i-1].last : 0;
        AnimatedCycleNode * after = (i+1 < chain.size()) ? chain[i+1].node : 0;
        foreach(AnimatedCycleNode * n, chain[i].path)
        {
            n->setBefore(before);
            n->setAfter(after);
        }
    }
}

// Create the nodes of an animated cycle which is a ring of inbetween open edges.
// Returns the first edge node, or 0 if the plan is empty or inconsistent.
//
// For each step j of the ring: a chain of edge nodes (the inbetween edge, or
// the chain of inbetween edges and key edges when it has been keyframed), and
// the column of nodes of the animated vertex at its start (in the traversal
// direction): the inbetween vertices composing it, and the key vertices
// in-between them. before = after = NULL at the ends of the chains: the key
// cells at the first/last frame are the temporal boundary of the animated cycle.
AnimatedCycleNode * createRingNodes(const CyclePlan & plan, const QList<EdgeChain> & composites, bool reversed)
{
    const int r = static_cast<int>(plan.steps.size());
    if(r == 0)
        return 0;

    QList<TChain> edgeChains;
    QList<TChain> columns;
    QList<AnimatedCycleNode*> allNodes;
    bool ok = true;

    for(int j=0; j<r && ok; ++j)
    {
        const Step & step = plan.steps[j];
        if(step.edge < 0 || step.edge >= composites.size())
        {
            ok = false;
            break;
        }
        const EdgeChain & comp = composites[step.edge];
        const int m = comp.links.size();
        TChain edgeChain;
        TChain column;

        for(int q=0; q<m && ok; ++q)
        {
            const int k = reversed ? m - 1 - q : q;   // link number, q = position in time
            InbetweenEdge * ie = comp.links[k];
            const bool forward = step.side ? comp.rel[k] : !comp.rel[k];

            TNode t;
            if(!makeTNode(ie, forward, t))
            {
                ok = false;
                break;
            }
            edgeChain << t;
            allNodes << t.node;

            // key edges between this link and the next one in time: a path of halfedges
            if(q + 1 < m)
            {
                const int a = reversed ? k - 1 : k;   // link which ends with this key path
                const Path farPath = reversed ? comp.links[a]->beforePath() : comp.links[a]->afterPath();
                const int n = (farPath.type() == Path::OpenHalfedgeList) ? farPath.size() : 0;
                if(n < 1)
                {
                    ok = false;
                    break;
                }
                // direction of the traversal of the ring along this path
                const bool along = step.side ? comp.rel[a] : !comp.rel[a];
                TNode kt;
                for(int i=0; i<n && ok; ++i)
                {
                    const KeyHalfedge h = along ? farPath[i] : farPath[n - 1 - i];
                    const bool nodeSide = along ? h.side : !h.side;
                    TNode edgeNode;
                    if(!makeTNode(h.edge, nodeSide, edgeNode))
                    {
                        ok = false;
                        break;
                    }
                    allNodes << edgeNode.node;
                    if(i == 0)
                    {
                        kt = edgeNode;
                    }
                    else
                    {
                        // the vertex between the previous halfedge and this one
                        TNode vertexNode;
                        const KeyHalfedge prev = KeyHalfedge(kt.last->cell()->toKeyEdge(), kt.last->side());
                        if(!makeTNode(prev.endVertex(), true, vertexNode))
                        {
                            ok = false;
                            break;
                        }
                        allNodes << vertexNode.node;
                        kt.path << vertexNode.node << edgeNode.node;
                        kt.last = edgeNode.node;
                    }
                }
                if(!ok)
                    break;
                edgeChain << kt;
            }

            // column of the start vertex
            const AnimatedVertex av = forward ? ie->startAnimatedVertex() : ie->endAnimatedVertex();
            for(int i=0; i<av.size() && ok; ++i)
            {
                TNode vt;
                if(!column.isEmpty())
                {
                    if(!makeTNode(av[i]->beforeVertex(), true, vt))
                    {
                        ok = false;
                        break;
                    }
                    column << vt;
                    allNodes << vt.node;
                }
                if(!makeTNode(av[i], true, vt))
                {
                    ok = false;
                    break;
                }
                column << vt;
                allNodes << vt.node;
            }
        }
        edgeChains << edgeChain;
        columns << column;
    }

    for(int j=0; j<r && ok; ++j)
    {
        const TChain & E = edgeChains[j];
        const TChain & V = columns[j];
        const TChain & Vnext = columns[(j + 1) % r];
        const TChain & Eprevious = edgeChains[(j + r - 1) % r];
        if(E.isEmpty() || V.isEmpty() || Vnext.isEmpty())
        {
            ok = false;
            break;
        }
        linkInTime(E);
        linkInTime(V);

        for(int q=0; q<E.size() && ok; ++q)
        {
            AnimatedCycleNode * previous = E[q].key ? findKeyNode(V, E[q].lo) : lastOverlapping(V, E[q]);
            AnimatedCycleNode * next = E[q].key ? findKeyNode(Vnext, E[q].lo) : firstOverlapping(Vnext, E[q]);
            if(!previous || !next)
            {
                ok = false;
                break;
            }
            E[q].node->setPrevious(previous);
            E[q].last->setNext(next);
            // inside a path of key edges: g1 v1 g2 ... gn
            for(int i=0; i+1<E[q].path.size(); ++i)
            {
                E[q].path[i]->setNext(E[q].path[i+1]);
                E[q].path[i+1]->setPrevious(E[q].path[i]);
            }
        }
        for(int q=0; q<V.size() && ok; ++q)
        {
            AnimatedCycleNode * next = findContaining(E, V[q]);
            AnimatedCycleNode * previous = findContaining(Eprevious, V[q], true);
            if(!previous || !next)
            {
                ok = false;
                break;
            }
            V[q].node->setNext(next);
            V[q].node->setPrevious(previous);
        }
    }

    if(!ok)
    {
        foreach(AnimatedCycleNode * n, allNodes)
            delete n;
        return 0;
    }
    return edgeChains.first().first().node;
}

// A loop of n open key edges met at an intermediate time (a key closed edge which has been split by
// key vertices): the ring e0 v0 e1 v1 ... e(n-1) v(n-1) of 2n nodes, where vi is the end vertex of ei
// in the direction of the traversal, like AnimatedCycle::replaceEdges() does for a closed key edge.
// 'forward' tells whether the cycle c is traversed in its own direction.
// Returns the nodes in the order of the ring: the first one is the first edge node.
QList<AnimatedCycleNode*> createKeyLoopNodes(const Cycle & c, bool forward)
{
    QList<AnimatedCycleNode*> nodes;
    const int n = c.size();
    for(int i=0; i<n; ++i)
    {
        const KeyHalfedge h = forward ? c[i] : c[n - 1 - i];
        const bool nodeSide = forward ? h.side : !h.side;
        AnimatedCycleNode * edgeNode = new AnimatedCycleNode(h.edge);
        edgeNode->setSide(nodeSide);
        AnimatedCycleNode * vertexNode = new AnimatedCycleNode(KeyHalfedge(h.edge, nodeSide).endVertex());
        vertexNode->setSide(true);
        nodes << edgeNode << vertexNode;
    }
    const int m = nodes.size();
    for(int i=0; i<m; ++i)
    {
        nodes[i]->setNext(nodes[(i + 1) % m]);
        nodes[i]->setPrevious(nodes[(i + m - 1) % m]);
    }
    return nodes;
}

// Closed inbetween edge chain: ie - key closed edge, key vertex or loop of key edges - ie - ...
// Each element of the chain is a "stage": one self-looping node, or the ring of a key loop. All the nodes
// of a stage have as before/after the first node of the previous/next stage (like replaceEdges() does
// in the closed case).
AnimatedCycleNode * createClosedChainNodes(const EdgeChain & comp, bool side, bool reversed)
{
    QList< QList<AnimatedCycleNode*> > stages;   // in the order in which the cells are met from the face
    const int m = comp.links.size();
    bool ok = m > 0;
    for(int k=0; k<m && ok; ++k)
    {
        // does the traversal go in the direction of link k?
        const bool forward = (side == comp.rel[k]);
        QList<AnimatedCycleNode*> stage;
        stage << createSelfLoopNode(comp.links[k], forward);
        stages << stage;
        if(k + 1 < m)
        {
            const Cycle c = reversed ? comp.links[k]->beforeCycle() : comp.links[k]->afterCycle();
            QList<AnimatedCycleNode*> keyStage;
            if(c.type() == Cycle::SingleVertex)
            {
                keyStage << createSelfLoopNode(c.singleVertex(), true);
            }
            else if(c.type() == Cycle::ClosedHalfedge)
            {
                const KeyHalfedge h = c.closedHalfedge();
                keyStage << createSelfLoopNode(h.edge, forward ? h.side : !h.side);
            }
            else if(c.type() == Cycle::OpenHalfedgeList && c.size() > 0)
            {
                keyStage = createKeyLoopNodes(c, forward);
            }
            else
            {
                ok = false;
            }
            if(!keyStage.isEmpty())
                stages << keyStage;
        }
    }
    if(!ok)
    {
        foreach(const QList<AnimatedCycleNode*> & stage, stages)
            foreach(AnimatedCycleNode * n, stage)
                delete n;
        return 0;
    }
    if(reversed)
        std::reverse(stages.begin(), stages.end());
    for(int i=0; i<stages.size(); ++i)
    {
        AnimatedCycleNode * before = (i > 0) ? stages[i-1].first() : 0;
        AnimatedCycleNode * after = (i + 1 < stages.size()) ? stages[i+1].first() : 0;
        foreach(AnimatedCycleNode * n, stages[i])
        {
            n->setBefore(before);
            n->setAfter(after);
        }
    }
    return stages.first().first();
}

// Inbetween vertex chain: iv - key vertex - iv - ...
AnimatedCycleNode * createVertexChainNodes(const QList<InbetweenVertex*> & links, bool reversed)
{
    QList<Cell*> cells;
    QList<bool> sides;
    for(int k=0; k<links.size(); ++k)
    {
        cells << links[k];
        sides << true;
        if(k + 1 < links.size())
        {
            cells << (reversed ? links[k]->beforeVertex() : links[k]->afterVertex());
            sides << true;
        }
    }
    return createSelfLoopChain(cells, sides, reversed);
}

// The nodes of an animated cycle from a grid of plain data (see "Layered rings" above), which has been built and
// checked on its own: the cells are found by their ids. Returns the root, or 0 if anything is inconsistent (the
// reason is in 'why').
AnimatedCycleNode * createNodesFromGrid(const std::vector<GNode> & grid, int root, const Gathered & g, QString * why)
{
    QMap<int, InbetweenVertex*> cellsById;
    for(int k=0; k<g.layeredVertices.size(); ++k)
        cellsById[g.layeredVertices[k]->id()] = g.layeredVertices[k];

    const int num = static_cast<int>(grid.size());
    QList<AnimatedCycleNode*> nodes;
    bool ok = true;
    for(int k=0; k<num && ok; ++k)
    {
        const GNode & n = grid[static_cast<std::size_t>(k)];
        Cell * cell = 0;
        bool side = true;
        switch(n.kind)
        {
        case GNode::EdgeCell:
            if(n.ref >= 0 && n.ref < g.layeredEdges.size())
                cell = g.layeredEdges[n.ref];
            side = n.side;
            break;
        case GNode::ClosedCell:
            if(n.ref >= 0 && n.ref < g.layeredClosed.size())
                cell = g.layeredClosed[n.ref];
            side = n.side;
            break;
        case GNode::VertexCell:
            cell = cellsById.value(n.ref);
            break;
        case GNode::KeyEdge:
        case GNode::KeyClosedEdge:
            cell = g.keyEdges.value(n.ref);
            side = n.side;
            break;
        case GNode::KeyVertex:
            if(n.vsrc == 2)
            {
                if(InbetweenVertex * iv = cellsById.value(n.ref))
                    cell = iv->afterVertex();
            }
            else if(n.vsrc == 3)
            {
                cell = g.keyVertices.value(n.ref);
            }
            else if(KeyEdge * e = g.keyEdges.value(n.ref))
            {
                const KeyHalfedge h(e, n.side);
                cell = (n.vsrc == 1) ? h.startVertex() : h.endVertex();
            }
            break;
        }
        if(!cell)
        {
            ok = false;
            break;
        }
        AnimatedCycleNode * node = new AnimatedCycleNode(cell);
        node->setSide(side);
        nodes << node;
    }

    // The key cells have been found in several ways: they have to be the same
    for(int k=0; k<num && ok; ++k)
    {
        const GNode & n = grid[static_cast<std::size_t>(k)];
        if(n.kind == GNode::KeyEdge)
        {
            const KeyHalfedge h(nodes[k]->cell()->toKeyEdge(), n.side);
            ok = (nodes[n.previous]->cell() == h.startVertex()) && (nodes[n.next]->cell() == h.endVertex());
        }
        else if(n.kind == GNode::VertexCell)
        {
            InbetweenVertex * iv = nodes[k]->cell()->toInbetweenVertex();
            if(n.after >= 0 && grid[static_cast<std::size_t>(n.after)].kind == GNode::KeyVertex)
                ok = ok && (nodes[n.after]->cell() == iv->afterVertex());
            if(n.before >= 0 && grid[static_cast<std::size_t>(n.before)].kind == GNode::KeyVertex)
                ok = ok && (nodes[n.before]->cell() == iv->beforeVertex());
        }
        else if(n.kind == GNode::EdgeCell)
        {
            // an inbetween open edge which ends on / grows from a key vertex (it is not made of key edges there)
            InbetweenEdge * ie = nodes[k]->cell()->toInbetweenEdge();
            if(n.after >= 0 && grid[static_cast<std::size_t>(n.after)].kind == GNode::KeyVertex)
            {
                const Path p = ie->afterPath();
                ok = ok && p.type() == Path::SingleVertex && p.singleVertex() == nodes[n.after]->cell();
            }
            if(n.before >= 0 && grid[static_cast<std::size_t>(n.before)].kind == GNode::KeyVertex)
            {
                const Path p = ie->beforePath();
                ok = ok && p.type() == Path::SingleVertex && p.singleVertex() == nodes[n.before]->cell();
            }
        }
        else if(n.kind == GNode::ClosedCell)
        {
            // a closed inbetween edge which goes to / comes from a key cycle made of the key cell of the next node
            InbetweenEdge * ie = nodes[k]->cell()->toInbetweenEdge();
            if(n.after >= 0)
            {
                const GNode & a = grid[static_cast<std::size_t>(n.after)];
                const Cycle c = ie->afterCycle();
                if(a.kind == GNode::KeyVertex && a.vsrc == 3)
                    ok = ok && c.type() == Cycle::SingleVertex && c.singleVertex() == nodes[n.after]->cell();
                else if(a.kind == GNode::KeyClosedEdge)
                    ok = ok && c.type() == Cycle::ClosedHalfedge && c.closedHalfedge().edge == nodes[n.after]->cell();
                else if(a.kind == GNode::KeyEdge || a.kind == GNode::KeyVertex)
                    ok = ok && c.type() == Cycle::OpenHalfedgeList;
            }
            if(n.before >= 0)
            {
                const GNode & b = grid[static_cast<std::size_t>(n.before)];
                const Cycle c = ie->beforeCycle();
                if(b.kind == GNode::KeyVertex && b.vsrc == 3)
                    ok = ok && c.type() == Cycle::SingleVertex && c.singleVertex() == nodes[n.before]->cell();
                else if(b.kind == GNode::KeyClosedEdge)
                    ok = ok && c.type() == Cycle::ClosedHalfedge && c.closedHalfedge().edge == nodes[n.before]->cell();
                else if(b.kind == GNode::KeyEdge || b.kind == GNode::KeyVertex)
                    ok = ok && c.type() == Cycle::OpenHalfedgeList;
            }
        }
    }
    if(!ok)
    {
        foreach(AnimatedCycleNode * node, nodes)
            delete node;
        if(why)
            *why = QObject::tr("the key vertices and key edges do not match the inbetween cells");
        return 0;
    }

    for(int k=0; k<num; ++k)
    {
        const GNode & n = grid[static_cast<std::size_t>(k)];
        nodes[k]->setPrevious(nodes[n.previous]);
        nodes[k]->setNext(nodes[n.next]);
        nodes[k]->setBefore(n.before >= 0 ? nodes[n.before] : 0);
        nodes[k]->setAfter(n.after >= 0 ? nodes[n.after] : 0);
    }
    return nodes[root];
}

// The animated cycle of a layered ring (see "Layered rings" above): the grid of nodes is built and checked on
// plain data, then the nodes are created from it. Returns 0 if anything is inconsistent (the reason is in 'why').
AnimatedCycleNode * createLayeredNodes(const CyclePlan & plan, const Gathered & g, QString * why)
{
    std::vector<GNode> grid;
    int root = -1;
    std::string reason;
    if(g.reversed || !buildLayerGrid(g.input, plan, grid, root, reason))
    {
        if(why)
            *why = QString::fromStdString(g.reversed ? std::string("the face is the later one") : reason);
        return 0;
    }
    return createNodesFromGrid(grid, root, g, why);
}

// The animated cycle of a staged cycle: same.
AnimatedCycleNode * createStagedNodes(const CyclePlan & plan, const Gathered & g, QString * why)
{
    std::vector<GNode> grid;
    int root = -1;
    std::string reason;
    if(g.reversed || !buildStagedGrid(g.input, plan, grid, root, reason))
    {
        if(why)
            *why = QString::fromStdString(g.reversed ? std::string("the face is the later one") : reason);
        return 0;
    }
    return createNodesFromGrid(grid, root, g, why);
}

AnimatedCycleNode * createNodesFromPlan(const CyclePlan & plan, const Gathered & g, QString * why = 0)
{
    switch(plan.kind)
    {
    case CyclePlan::ClosedEdgeNode:
        return createClosedChainNodes(g.closedEdges[plan.index], plan.side, g.reversed);
    case CyclePlan::SteinerVertex:
        return createVertexChainNodes(g.vertexLinks[plan.index], g.reversed);
    case CyclePlan::OpenRing:
        return createRingNodes(plan, g.openEdges, g.reversed);
    case CyclePlan::LayeredRing:
        return createLayeredNodes(plan, g, why);
    case CyclePlan::StagedCycle:
        return createStagedNodes(plan, g, why);
    }
    return 0;
}

// Has the inbetween face a temporal neighbour 'other' in the given direction?
bool alreadyConnected(KeyFace * face, KeyCell * other, bool faceIsFirst)
{
    CellSet star = faceIsFirst ? face->temporalStarAfter() : face->temporalStarBefore();
    foreach(Cell * c, star)
    {
        InbetweenFace * existing = c->toInbetweenFace();
        if(!existing)
            continue;
        KeyCellSet others = faceIsFirst ? existing->afterCells() : existing->beforeCells();
        if(others.contains(other))
            return true;
    }
    return false;
}

// ------------------------ Closed inbetween edges ----------------------------
//
// When the inbetween vertices and edges needed by an inbetween face do not
// exist, the boundary cycle of the face is interpolated by a closed inbetween
// edge instead. A closed inbetween edge goes from any cycle to any other cycle
// (closed edge, loop of edges, or even a single vertex); it does not need any
// inbetween vertex. Its sampling at intermediate times is the average of
// the samplings of the two cycles, point by point (cf. Cycle::sample()), so the
// starting point and the orientation of the second cycle must be chosen to
// make the correspondence as natural as possible.

const int kAlignSamples = 128;

std::vector<Pt> sampleForAlignment(const Cycle & cycle)
{
    // Make sure the sampling starts at the beginning of the cycle
    Cycle c = cycle;
    c.setStartingPoint(0.0);
    QList<Eigen::Vector2d> samples;
    c.sample(kAlignSamples, samples);

    std::vector<Pt> res;
    for(int i=0; i<samples.size(); ++i)
        res.push_back(Pt(samples[i][0], samples[i][1]));
    return res;
}

// The same cycle, traversed the other way round
Cycle reversedCycle(const Cycle & cycle)
{
    if(cycle.type() == Cycle::ClosedHalfedge)
    {
        const KeyHalfedge h = cycle.closedHalfedge();
        return Cycle(QList<KeyHalfedge>() << KeyHalfedge(h.edge, !h.side));
    }
    if(cycle.type() == Cycle::OpenHalfedgeList)
    {
        QList<KeyHalfedge> list;
        for(int i=cycle.size()-1; i>=0; --i)
        {
            const KeyHalfedge h = cycle[i];
            list << KeyHalfedge(h.edge, !h.side);
        }
        return Cycle(list);
    }
    return cycle;
}

// The candidates for the second cycle, given a cycle of the other frame: the
// cycle in both directions.
QList<Cycle> bothDirections(const Cycle & cycle)
{
    QList<Cycle> res;
    res << cycle;
    if(cycle.type() != Cycle::SingleVertex)
        res << reversedCycle(cycle);
    return res;
}

// Create the closed inbetween edge from 'faceCycle' (a boundary cycle of a key
// face) to the best of 'candidates' (cycles of the other frame). 'faceIsFirst'
// tells whether the face is the earlier frame.
InbetweenEdge * createClosedEdge(VAC * vac, const Cycle & faceCycleIn, const QList<Cycle> & candidates,
                                 bool faceIsFirst)
{
    if(candidates.isEmpty())
        return 0;

    Cycle faceCycle = faceCycleIn;
    faceCycle.setStartingPoint(0.0);

    // Which candidate, and where does the second cycle start?
    int chosen = 0;
    std::size_t shift = 0;
    bool pointCycle = (faceCycle.type() == Cycle::SingleVertex);
    for(int k=0; k<candidates.size(); ++k)
    {
        if(candidates[k].type() == Cycle::SingleVertex)
            pointCycle = true;
    }
    if(!pointCycle)
    {
        const std::vector<Pt> faceSamples = sampleForAlignment(faceCycle);
        bool first = true;
        double bestCost = 0;
        for(int k=0; k<candidates.size(); ++k)
        {
            const std::vector<Pt> candidateSamples = sampleForAlignment(candidates[k]);
            Alignment a;
            if(faceIsFirst)
            {
                // The candidate is the second cycle: it is the one which is shifted.
                a = chooseAlignment(faceSamples, std::vector< std::vector<Pt> >(1, candidateSamples));
            }
            else
            {
                // The face is the second cycle: it is the one which is shifted.
                a = chooseAlignment(candidateSamples, std::vector< std::vector<Pt> >(1, faceSamples));
            }
            if(first || a.cost < bestCost)
            {
                first = false;
                bestCost = a.cost;
                chosen = k;
                shift = a.shift;
            }
        }
    }

    InbetweenEdge * ie = faceIsFirst ?
                vac->newInbetweenEdge(faceCycle, candidates[chosen]) :
                vac->newInbetweenEdge(candidates[chosen], faceCycle);
    if(ie && shift != 0)
        ie->setAfterCycleStartingPoint(double(shift) / double(kAlignSamples));
    return ie;
}

// ------------------------------ Face <-> Face ------------------------------
//
// An inbetween face is bounded, for each cycle of the key face at t1, by an
// animated cycle: a ring of nodes alternating between inbetween edges and the
// inbetween vertices they share (cf. Section 5.3.14 of Boris Dalstein's PhD
// thesis, and the code of VAC::motionPaste() for the simplest case).
//
// If the inbetween vertices/edges have already been created (also when they
// have been keyframed at intermediate times, or when they connect paths of
// several key edges), the animated cycles are made of them: for each cycle of
// the first face, this finds the ring of existing inbetween cells which goes
// around it and ends exactly on a cycle of the second face (the actual search
// is in the "pure" part above).
//
// Otherwise, the cycle is interpolated by a closed inbetween edge, which is
// created on the fly towards the cycle of the second face which suits it best.

#define IFEXT_FAIL(message) \
    do { if(error) { *error = (message); } return 0; } while(0)

// The first items of a list, as text
QString limitedJoin(const QStringList & items, const QString & separator, int maxItems)
{
    QString res;
    for(int i=0; i<items.size() && i<maxItems; ++i)
    {
        if(i > 0)
            res += separator;
        res += items[i];
    }
    if(items.size() > maxItems)
        res += separator + QString("...");
    return res;
}

// A boundary cycle of a key face, in words
QString describeCycle(const Cycle & c)
{
    switch(c.type())
    {
    case Cycle::SingleVertex:
        return QObject::tr("a point (vertex ID %1)").arg(c.singleVertex()->id());
    case Cycle::ClosedHalfedge:
        return QObject::tr("a closed curve (edge ID %1)").arg(c.closedHalfedge().edge->id());
    case Cycle::OpenHalfedgeList:
    {
        // A cycle which goes along every one of its edges in both directions is made of strokes
        // inside of the face (a dangling stroke, or a tree of them)
        QMap<int, int> numSides;
        QStringList ids;
        for(int i=0; i<c.size(); ++i)
        {
            const KeyHalfedge h = c[i];
            if(!numSides.contains(h.edge->id()))
                ids << QString::number(h.edge->id());
            numSides[h.edge->id()] |= h.side ? 1 : 2;
        }
        bool strokes = true;
        foreach(int sides, numSides)
        {
            if(sides != 3)
                strokes = false;
        }
        const QString list = limitedJoin(ids, QString(", "), 6);
        if(strokes)
            return QObject::tr("strokes inside the face (edge IDs %1)").arg(list);
        return QObject::tr("a loop of %1 edges (edge IDs %2)").arg(c.size()).arg(list);
    }
    case Cycle::Invalid:
        break;
    }
    return QObject::tr("an invalid cycle");
}

// What to tell when a boundary cycle is interpolated by a closed inbetween edge although some inbetween open
// edges start from its key edges: they do not make a closed ring which ends on a cycle of the other face.
QString incompleteRingNote(const Gathered & g, const Cyc & c, int faceId)
{
    if(c.kind != EdgeListCycle)
        return QString();
    QSet<int> keyEdges;
    QStringList uncovered;
    for(std::size_t k=0; k<c.halves.size(); ++k)
        keyEdges << c.halves[k].edge;
    QSet<int> covered;
    QStringList starting;
    for(std::size_t k=0; k<g.input.rawEdges.size(); ++k)
    {
        const OpenEdge & e = g.input.rawEdges[k];
        if(e.nearRank != 0)
            continue;
        bool touches = false;
        for(std::size_t q=0; q<e.before.size(); ++q)
        {
            if(keyEdges.contains(e.before[q].edge))
            {
                covered << e.before[q].edge;
                touches = true;
            }
        }
        if(touches)
            starting << QString::number(e.id);
    }
    if(starting.isEmpty())
        return QString();
    foreach(int id, keyEdges)
    {
        if(!covered.contains(id))
            uncovered << QString::number(id);
    }
    QString text = QObject::tr("Face %1: some inbetween open edges start from a boundary cycle (inbetween edge IDs %2), "
                               "but they do not make a closed ring which goes all the way to a boundary cycle of the "
                               "other face").arg(faceId).arg(limitedJoin(starting, QString(", "), 8));
    if(!uncovered.isEmpty())
        text += QObject::tr(" (key edges not covered: IDs %1)").arg(limitedJoin(uncovered, QString(", "), 8));
    text += QObject::tr(". A closed inbetween edge interpolates this cycle instead.");
    return text;
}

// Is there already an inbetween face from f1 to f2? One without any boundary cycle is returned, to be filled in.
// `connected` tells that there is one which has cycles.
InbetweenFace * emptyInbetweenFaceBetween(KeyFace * f1, KeyFace * f2, bool & connected)
{
    connected = false;
    QList<Cell*> candidates;
    foreach(Cell * c, f1->temporalStarAfter())
        candidates << c;
    foreach(Cell * c, f2->temporalStarBefore())
        candidates << c;
    foreach(Cell * c, candidates)
    {
        InbetweenFace * existing = c->toInbetweenFace();
        if(!existing || !existing->afterFaces().contains(f2))
            continue;
        const QSet<KeyFace*> before = existing->beforeFaces();
        if(!before.isEmpty() && !before.contains(f1))
            continue;   // goes from another face
        if(existing->numAnimatedCycles() == 0 && existing->afterFaces().size() == 1 && before.size() <= 1)
            return existing;
        if(before.contains(f1))
            connected = true;
    }
    return 0;
}

// ------------------------- Several cells which go together -------------------------
//
// A face which splits into several faces (or several faces which merge into one) at a frame, with the points (key
// vertices), the strokes (key open edges) and the closed curves (key closed edges) which come along: the cells of a
// frame make a group. The boundary of the group is the boundary of the union of its cells: one cycle for each
// connected part (see unionWalks() in "Layered rings" above): the faces which touch along edges or at vertices make
// one closed walk of the key edges, a stroke which touches them is gone along forth and back in that walk, a stroke
// or a point which does not touch anything is a cycle of its own, as a closed edge is. These cycles are used in place
// of the cycles of a single face, so that everything which works for two faces (existing rings of inbetween edges,
// layered rings, staged cycles through intermediate keyframes, a closed inbetween edge) works for two groups.

struct CellGroup
{
    QList<KeyFace*> faces;
    QList<KeyCell*> others;      // key vertices and key edges which are not (only) part of the boundary of the faces

    bool isEmpty() const { return faces.isEmpty() && others.isEmpty(); }
    bool isSingleFace() const { return faces.size() == 1 && others.isEmpty(); }
    Time time() const { return !faces.isEmpty() ? faces[0]->time() : others[0]->time(); }
};

// A halfedge with the ids of its vertices and the directions in which it leaves them
GeoHalf geoHalfOf(KeyHalfedge h)      // (a copy: leftDer() and rightDer() are not const)
{
    GeoHalf gh;
    gh.h = Half(h.edge->id(), h.side);
    gh.startVertex = h.startVertex() ? h.startVertex()->id() : -1;
    gh.endVertex = h.endVertex() ? h.endVertex()->id() : -1;
    if(gh.startVertex >= 0 && gh.endVertex >= 0)
    {
        const Eigen::Vector2d left = h.leftDer();
        const Eigen::Vector2d right = h.rightDer();
        gh.startAngle = std::atan2(left[1], left[0]);
        gh.endAngle = std::atan2(-right[1], -right[0]);
    }
    return gh;
}

// The cycle (closed edge, or list of halfedges with vertices) as a lobe of the union; false if it is neither
bool lobeOfCycle(const Cycle & c, double area, QMap<int, KeyEdge*> & edges, GeoLobe & lobe)
{
    lobe = GeoLobe();
    lobe.area = area;
    if(c.type() == Cycle::ClosedHalfedge)
    {
        const KeyHalfedge h = c.closedHalfedge();
        lobe.halves.push_back(geoHalfOf(h));
        edges[h.edge->id()] = h.edge;
        return true;
    }
    if(c.type() != Cycle::OpenHalfedgeList)
        return false;
    for(int i=0; i<c.size(); ++i)
    {
        const KeyHalfedge h = c[i];
        lobe.halves.push_back(geoHalfOf(h));
        edges[h.edge->id()] = h.edge;
    }
    return !lobe.halves.empty();
}

// The cycles which make the boundary of the cells of a group: the cycles of the face if there is only one, else the
// walks along the boundary of their union, with the cycles of the points. False if there is none (and why).
bool cyclesOfCellSet(const CellGroup & group, QList<Cycle> & cycles, QString & why)
{
    cycles.clear();
    if(group.isSingleFace())
    {
        cycles = cyclesOf(group.faces[0]);
        return true;
    }

    std::vector<GeoLobe> lobes;
    QMap<int, KeyEdge*> edges;
    QList<Cycle> alone;                 // the cycles of a single vertex, which are not walks
    QList<KeyVertex*> points;

    foreach(KeyFace * f, group.faces)
    {
        const QList<Cycle> cs = cyclesOf(f);
        if(cs.isEmpty())
        {
            why = QObject::tr("Face %1 has no boundary cycle.").arg(f->id());
            return false;
        }
        // the outer boundary of a face is the cycle which encloses the largest area, the other ones are its holes
        std::vector<double> areas(cs.size(), 0.0);
        int outer = -1;
        double best = -1;
        for(int i=0; i<cs.size(); ++i)
        {
            if(!cs[i].isValid())
            {
                why = QObject::tr("Face %1 has an invalid boundary cycle.").arg(f->id());
                return false;
            }
            if(cs[i].type() == Cycle::SingleVertex)
                continue;
            areas[i] = signedArea(sampleForAlignment(cs[i]));
            if(std::fabs(areas[i]) > best)
            {
                best = std::fabs(areas[i]);
                outer = i;
            }
        }
        for(int i=0; i<cs.size(); ++i)
        {
            if(cs[i].type() == Cycle::SingleVertex)
            {
                alone << cs[i];
                continue;
            }
            GeoLobe lobe;
            if(!lobeOfCycle(cs[i], areas[i], edges, lobe))
            {
                why = QObject::tr("Face %1 has a boundary cycle which is not made of key edges.").arg(f->id());
                return false;
            }
            lobe.hole = (i != outer);
            lobes.push_back(lobe);
        }
    }
    foreach(KeyCell * c, group.others)
    {
        if(KeyVertex * v = c->toKeyVertex())
        {
            points << v;
            continue;
        }
        KeyEdge * e = c->toKeyEdge();
        if(!e)
            continue;
        GeoLobe lobe;
        if(e->isClosed() || e->startVertex() == e->endVertex())
        {
            // a closed curve: it is a cycle on its own, in the direction it has
            const Cycle curve(QList<KeyHalfedge>() << KeyHalfedge(e, true));
            if(!curve.isValid() || !lobeOfCycle(curve, signedArea(sampleForAlignment(curve)), edges, lobe))
            {
                why = QObject::tr("The edge %1 is not a valid curve.").arg(e->id());
                return false;
            }
        }
        else
        {
            // a stroke: gone along forth and back
            edges[e->id()] = e;
            lobe.stroke = true;
            lobe.halves.push_back(geoHalfOf(KeyHalfedge(e, true)));
            lobe.halves.push_back(geoHalfOf(KeyHalfedge(e, false)));
        }
        lobes.push_back(lobe);
    }

    QSet<int> onWalks;
    if(!lobes.empty())
    {
        std::vector< std::vector<GeoHalf> > walks;
        if(!unionWalks(lobes, walks))
        {
            why = QObject::tr("The boundary of the selected cells is not a closed cycle of key edges (the cycle of a "
                              "face is not closed, or the cells cancel each other).");
            return false;
        }
        for(std::size_t w = 0; w < walks.size(); ++w)
        {
            QList<KeyHalfedge> halfedges;
            for(std::size_t i = 0; i < walks[w].size(); ++i)
            {
                KeyEdge * e = edges.value(walks[w][i].h.edge, 0);
                if(!e)
                {
                    why = QObject::tr("Internal error: unknown edge in the boundary of the selected cells.");
                    return false;
                }
                halfedges << KeyHalfedge(e, walks[w][i].h.side);
                if(walks[w][i].startVertex >= 0)
                    onWalks << walks[w][i].startVertex;
                if(walks[w][i].endVertex >= 0)
                    onWalks << walks[w][i].endVertex;
            }
            const Cycle cycle(halfedges);
            if(!cycle.isValid())
            {
                why = QObject::tr("The boundary of the selected cells is not a closed cycle.");
                return false;
            }
            cycles << cycle;
        }
    }
    // the points which are not on the boundary of the other cells are cycles of their own
    QSet<int> done;
    foreach(KeyVertex * v, points)
    {
        if(onWalks.contains(v->id()) || done.contains(v->id()))
            continue;
        done << v->id();
        cycles << Cycle(v);
    }
    foreach(const Cycle & c, alone)
    {
        const int id = c.singleVertex()->id();
        if(done.contains(id))
            continue;
        done << id;
        cycles << c;
    }
    if(cycles.isEmpty())
    {
        why = QObject::tr("The selected cells have no boundary.");
        return false;
    }
    return true;
}

// Is there already an inbetween face between the cells of two groups? One without any boundary cycle is returned,
// to be filled in; `connected` tells that there is one which has cycles.
InbetweenFace * emptyInbetweenFaceBetween(const CellGroup & group1, const CellGroup & group2, bool & connected)
{
    connected = false;
    InbetweenFace * res = 0;
    foreach(KeyFace * f1, group1.faces)
    {
        foreach(KeyFace * f2, group2.faces)
        {
            bool c = false;
            InbetweenFace * e = emptyInbetweenFaceBetween(f1, f2, c);
            if(c)
                connected = true;
            if(e && !res)
                res = e;
        }
        foreach(KeyCell * k, group2.others)
        {
            if(alreadyConnected(f1, k, true))
                connected = true;
        }
    }
    foreach(KeyFace * f2, group2.faces)
    {
        foreach(KeyCell * k, group1.others)
        {
            if(alreadyConnected(f2, k, false))
                connected = true;
        }
    }
    return res;
}

// The ids of the cells of a group, for the messages
QString idsOfGroup(const CellGroup & group)
{
    QStringList ids;
    foreach(KeyFace * f, group.faces)
        ids << QString::number(f->id());
    foreach(KeyCell * k, group.others)
        ids << QString::number(k->id());
    return ids.join(", ");
}

// The inbetween face from the cells of a group to the cells of another one, each group made of the cells of a frame:
// one face each (the usual case), or a face which splits into several faces, or several faces which merge, with
// points, strokes and closed curves which come along.
InbetweenFace * inbetweenGroups(VAC * vac, CellGroup group1, CellGroup group2, QString * error, QStringList * notes)
{
    if(group1.isEmpty() || group2.isEmpty())
        IFEXT_FAIL(QObject::tr("Invalid selection."));
    for(int k = 0; k < 2; ++k)
    {
        const CellGroup & group = k == 0 ? group1 : group2;
        const Time t = group.time();
        foreach(KeyFace * f, group.faces)
        {
            if(!f)
                IFEXT_FAIL(QObject::tr("Invalid face."));
            if(!(f->time() == t))
                IFEXT_FAIL(QObject::tr("The cells of a group must be at the same frame."));
        }
        foreach(KeyCell * c, group.others)
        {
            if(!c)
                IFEXT_FAIL(QObject::tr("Invalid cell."));
            if(!(c->time() == t))
                IFEXT_FAIL(QObject::tr("The cells of a group must be at the same frame."));
        }
    }

    // Make sure the first group is the earliest
    if(group1.time() == group2.time())
        IFEXT_FAIL(QObject::tr("The two faces are at the same frame."));
    if(group1.time() > group2.time())
        std::swap(group1, group2);
    const Time t2 = group2.time();

    // Do not create the same inbetween face twice. An inbetween face which has no boundary cycle yet (VPaint leaves
    // such a face when it has nothing to put in it, and its before face may be missing) is filled in instead.
    bool connected = false;
    InbetweenFace * reusable = emptyInbetweenFaceBetween(group1, group2, connected);
    if(connected)
        IFEXT_FAIL(QObject::tr("These two faces are already connected by an inbetween face."));

    // Convert the boundary of both groups to plain data
    QList<Cycle> cycles1;
    QList<Cycle> cycles2;
    {
        QString why;
        if(!cyclesOfCellSet(group1, cycles1, why))
            IFEXT_FAIL(why);
        if(!cyclesOfCellSet(group2, cycles2, why))
            IFEXT_FAIL(why);
    }
    Gathered g;
    foreach(const Cycle & cycle, cycles1)
    {
        if(!cycle.isValid())
            IFEXT_FAIL(QObject::tr("The first face has an invalid boundary cycle."));
        g.input.cycles1.push_back(toMatchingCycle(cycle));
    }
    foreach(const Cycle & cycle, cycles2)
    {
        if(!cycle.isValid())
            IFEXT_FAIL(QObject::tr("The second face has an invalid boundary cycle."));
        g.input.cycles2.push_back(toMatchingCycle(cycle));
    }
    const int n1 = cycles1.size();
    const int n2 = cycles2.size();
    if(n1 == 0 || n2 == 0)
        IFEXT_FAIL(QObject::tr("A face has no boundary cycle."));

    // Gather the inbetween cells going from the boundary of the first group to the frame of the second one
    gatherInbetweens(group1.faces, group1.others, t2, true, g);

    // Which cycle of the first face can be connected to which cycle of the second
    // one through the existing inbetween cells?
    std::vector< std::vector<CyclePlan> > plans(n1, std::vector<CyclePlan>(n2));
    std::vector< std::vector<char> > feasible(n1, std::vector<char>(n2, 0));
    for(int i=0; i<n1; ++i)
    {
        for(int j=0; j<n2; ++j)
        {
            if(findPlanForCycles(g.input, g.input.cycles1[i], g.input.cycles2[j], plans[i][j]))
                feasible[i][j] = 1;
        }
    }

    // Pair the cycles: the connected ones first, then by similarity of shape
    std::vector< std::vector<double> > cost(n1, std::vector<double>(n2, 0));
    {
        std::vector<Shape> shapes1, shapes2;
        for(int i=0; i<n1; ++i)
            shapes1.push_back(shapeOf(sampleForAlignment(cycles1[i])));
        for(int j=0; j<n2; ++j)
            shapes2.push_back(shapeOf(sampleForAlignment(cycles2[j])));
        for(int i=0; i<n1; ++i)
        {
            for(int j=0; j<n2; ++j)
                cost[i][j] = feasible[i][j] ? 0.0 : 1.0 + shapeDistance(shapes1[i], shapes2[j]);
        }
    }
    // partner[i]: the cycle of the second face for the cycle i of the first one, or -1 if there is none. When
    // the faces do not have the same number of cycles (strokes and points inside of a face are cycles too,
    // although they are not holes), the cycles left over are ignored: they are not part of the inbetween face.
    const std::vector<int> partner = (n1 == n2) ? assignMinCost(cost) : assignRect(cost, static_cast<std::size_t>(n2));
    const QString name1 = idsOfGroup(group1);
    const QString name2 = idsOfGroup(group2);
    if(notes && n1 != n2)
    {
        std::vector<char> taken(n2, 0);
        for(int i=0; i<n1; ++i)
        {
            if(partner[i] >= 0)
                taken[partner[i]] = 1;
        }
        QStringList left;
        const bool firstHasMore = n1 > n2;
        if(firstHasMore)
        {
            for(int i=0; i<n1; ++i)
            {
                if(partner[i] < 0)
                    left << describeCycle(cycles1[i]);
            }
        }
        else
        {
            for(int j=0; j<n2; ++j)
            {
                if(!taken[j])
                    left << describeCycle(cycles2[j]);
            }
        }
        const QString what = limitedJoin(left, QString("; "), 6);
        *notes << QObject::tr("The cells %1 have %2 boundary cycles and the cells %3 have %4 (strokes and points inside "
                              "a face count as cycles). The cycles of the cells %5 which have no counterpart were "
                              "ignored, they are not holes of the inbetween face: %6.")
                  .arg(name1).arg(n1).arg(name2).arg(n2).arg(firstHasMore ? name1 : name2).arg(what);
    }

    // Create the animated cycles
    QList<AnimatedCycle> animatedCycles;
    for(int i=0; i<n1; ++i)
    {
        const int j = partner[i];
        if(j < 0)
            continue;
        AnimatedCycleNode * root = 0;
        if(feasible[i][j])
        {
            QString why;
            root = createNodesFromPlan(plans[i][j], g, &why);
            if(!root && notes)
                *notes << QObject::tr("The cells %1: the inbetween edges found for a boundary cycle could not be used (%2). "
                                      "A closed inbetween edge interpolates it instead.")
                          .arg(name1).arg(why.isEmpty() ? QObject::tr("inconsistent data") : why);
        }
        if(!root)
        {
            if(cycles1[i].type() == Cycle::SingleVertex && cycles2[j].type() == Cycle::SingleVertex)
                IFEXT_FAIL(QObject::tr(
                    "A boundary cycle of the first face is reduced to a single vertex (ID %1), and so "
                    "is one of the second face (ID %2). Inbetween these two vertices first "
                    "(select them and press I).")
                    .arg(cycles1[i].singleVertex()->id()).arg(cycles2[j].singleVertex()->id()));

            if(notes && !feasible[i][j])
            {
                const QString note = incompleteRingNote(g, g.input.cycles1[i], group1.faces.isEmpty() ? -1 : group1.faces[0]->id());
                if(!note.isEmpty())
                    *notes << note;
            }
            InbetweenEdge * ie = createClosedEdge(vac, cycles1[i], bothDirections(cycles2[j]), true);
            if(ie)
                root = createSelfLoopNode(ie, true);
        }
        if(!root)
            IFEXT_FAIL(QObject::tr("Internal error: could not create an animated cycle."));

        // Note: the AnimatedCycle copies the nodes, and the temporary frees the original ones.
        animatedCycles << AnimatedCycle(root);
    }

    // Create the inbetween face
    QSet<KeyFace*> beforeFaces;
    foreach(KeyFace * f, group1.faces)
        beforeFaces << f;
    QSet<KeyFace*> afterFaces;
    foreach(KeyFace * f, group2.faces)
        afterFaces << f;
    InbetweenFace * inbetweenFace = 0;
    if(reusable)
    {
        foreach(KeyFace * f, group1.faces)
        {
            if(!reusable->beforeFaces().contains(f))
                reusable->addBeforeFace(f);
        }
        foreach(KeyFace * f, group2.faces)
        {
            if(!reusable->afterFaces().contains(f))
                reusable->addAfterFace(f);
        }
        for(int i=0; i<animatedCycles.size(); ++i)
            reusable->addAnimatedCycle(animatedCycles[i]);
        inbetweenFace = reusable;
    }
    else
    {
        inbetweenFace = vac->newInbetweenFace(animatedCycles, beforeFaces, afterFaces);
    }
    const QList<KeyFace*> & colorFaces = !group1.faces.isEmpty() ? group1.faces : group2.faces;
    if(!colorFaces.isEmpty())
        inbetweenFace->setColor(colorFaces[0]->color());

    if(notes && (group1.faces.size() + group1.others.size() > 1 || group2.faces.size() + group2.others.size() > 1))
    {
        *notes << QObject::tr("The cells %1 and the cells %2 are connected by one inbetween face (a face which splits "
                              "or several faces which merge, with the vertices and edges which come along).")
                  .arg(name1).arg(name2);
    }

    return inbetweenFace;
}

// The same for faces only
InbetweenFace * inbetweenFaceSets(VAC * vac, const QList<KeyFace*> & set1, const QList<KeyFace*> & set2, QString * error,
                                  QStringList * notes)
{
    CellGroup g1, g2;
    g1.faces = set1;
    g2.faces = set2;
    return inbetweenGroups(vac, g1, g2, error, notes);
}

InbetweenFace * inbetweenFaces(VAC * vac, KeyFace * f1, KeyFace * f2, QString * error, QStringList * notes = 0)
{
    QList<KeyFace*> set1, set2;
    set1 << f1;
    set2 << f2;
    return inbetweenFaceSets(vac, set1, set2, error, notes);
}

// ----------------------- Face <-> Key vertex / Key edge --------------------
//
// The face collapses to a point or to a curve (or, the other way round, grows
// from it). Each boundary cycle of the key face is interpolated, by a closed
// inbetween edge, to a cycle of the other frame made of:
//   - a key vertex: the cycle is reduced to this vertex (a "Shrink" of a
//     closed curve, as in VAC::inbetweenSelection());
//   - an open key edge e: the degenerate cycle going along e and back
//     (e, -e), i.e., the face is squashed onto e. The same goes for several
//     key edges forming a path (an edge on which vertices have been added);
//   - a closed key edge, or several key edges forming a loop: this closed
//     curve, in the orientation which suits the face best.
// Closed inbetween edges which already exist between the two are reused, as
// well as rings of open inbetween edges. The animated cycles of the inbetween
// face are made of these closed inbetween edges. The key face is the only
// spatial/temporal boundary on its side; there is none on the other side
// since the vertex/edge is itself the temporal boundary of the animated cycles.

// The vertex or the edges of the other frame as candidate cycles for the
// boundary of the face. Returns false (and sets the error) if they don't make
// a vertex, a path or a loop.
bool targetCycles(const QList<KeyCell*> & targets, QList<Cycle> & candidates, QString & error)
{
    candidates.clear();
    KeyVertexSet vertices;
    KeyEdgeSet edges;
    foreach(KeyCell * c, targets)
    {
        if(KeyVertex * v = c->toKeyVertex())
            vertices << v;
        else if(KeyEdge * e = c->toKeyEdge())
            edges << e;
    }

    if(edges.isEmpty())
    {
        if(vertices.size() != 1)
        {
            error = QObject::tr("Select exactly one vertex, or some connected edges, in the other frame.");
            return false;
        }
        candidates << Cycle(*vertices.begin());
        return true;
    }

    // Vertices may be selected along with the edges, if they belong to them
    foreach(KeyVertex * v, vertices)
    {
        bool belongs = false;
        foreach(KeyEdge * e, edges)
        {
            if(!e->isClosed() && (e->startVertex() == v || e->endVertex() == v))
                belongs = true;
        }
        if(!belongs)
        {
            error = QObject::tr("The selected vertex (ID %1) is not an end of the selected edges.").arg(v->id());
            return false;
        }
    }

    if(edges.size() == 1)
    {
        KeyEdge * e = *edges.begin();
        KeyHalfedge h(e, true);
        if(e->isClosed() || h.startVertex() == h.endVertex()) // closed edge, or loop
        {
            candidates << Cycle(QList<KeyHalfedge>() << KeyHalfedge(e, true));
            candidates << Cycle(QList<KeyHalfedge>() << KeyHalfedge(e, false));
        }
        else
        {
            candidates << Cycle(QList<KeyHalfedge>() << KeyHalfedge(e, true) << KeyHalfedge(e, false));
        }
    }
    else
    {
        const ProperCycle properCycle(edges);
        if(properCycle.isValid())
        {
            QList<KeyHalfedge> list;
            for(int i=0; i<properCycle.size(); ++i)
                list << properCycle[i];
            const Cycle cycle(list);
            candidates << cycle << reversedCycle(cycle);
        }
        else
        {
            const ProperPath properPath(edges);
            if(!properPath.isValid())
            {
                error = QObject::tr("The selected edges form neither a path nor a loop: select "
                                    "consecutive edges, without branching.");
                return false;
            }
            QList<KeyHalfedge> list;
            for(int i=0; i<properPath.size(); ++i)
                list << properPath[i];
            for(int i=properPath.size()-1; i>=0; --i)
                list << KeyHalfedge(properPath[i].edge, !properPath[i].side);
            candidates << Cycle(list);
        }
    }

    foreach(const Cycle & candidate, candidates)
    {
        if(!candidate.isValid())
        {
            error = QObject::tr("Could not build the boundary of the selected cells.");
            return false;
        }
    }
    return true;
}

InbetweenFace * inbetweenFaceWithCells(VAC * vac, KeyFace * face, const QList<KeyCell*> & targets, QString * error)
{
    if(!face || targets.isEmpty())
        IFEXT_FAIL(QObject::tr("Invalid selection."));
    const Time targetTime = targets.first()->time();
    foreach(KeyCell * c, targets)
    {
        if(!(c->time() == targetTime))
            IFEXT_FAIL(QObject::tr("The cells to which the face goes must all be in the same frame."));
    }
    if(face->time() == targetTime)
        IFEXT_FAIL(QObject::tr("The face and the other cells are at the same frame."));

    const bool faceIsFirst = face->time() < targetTime;

    foreach(KeyCell * c, targets)
    {
        if(alreadyConnected(face, c, faceIsFirst))
            IFEXT_FAIL(QObject::tr("This face and these cells are already connected by an inbetween face."));
    }

    // Boundary of the face
    const QList<Cycle> cycles = cyclesOf(face);
    if(cycles.isEmpty())
        IFEXT_FAIL(QObject::tr("The face has no boundary cycle."));
    foreach(const Cycle & cycle, cycles)
    {
        if(!cycle.isValid())
            IFEXT_FAIL(QObject::tr("The face has an invalid boundary cycle."));
    }

    // Cycles of the other frame the boundary of the face can go to or come from
    QList<Cycle> candidates;
    {
        QString message;
        if(!targetCycles(targets, candidates, message))
            IFEXT_FAIL(message);
    }

    // Look for inbetween cells which already do the job
    Gathered g;
    gatherInbetweens(face, targetTime, faceIsFirst, g);

    const int n = cycles.size();
    std::vector<CyclePlan> plans(n);
    std::vector<char> found(n, 0);
    for(int i=0; i<n; ++i)
    {
        const Cyc c1 = toMatchingCycle(cycles[i]);
        for(int k=0; k<candidates.size() && !found[i]; ++k)
        {
            if(findPlanForCycles(g.input, c1, toMatchingCycle(candidates[k]), plans[i]))
                found[i] = 1;
        }
        if(!found[i] && cycles[i].type() == Cycle::SingleVertex)
        {
            IFEXT_FAIL(QObject::tr(
                "A boundary cycle of the face is reduced to a single vertex (ID %1). "
                "Inbetween it first.").arg(cycles[i].singleVertex()->id()));
        }
    }

    // Create what is missing: for each remaining cycle, a closed inbetween edge
    QList<AnimatedCycle> animatedCycles;
    for(int i=0; i<n; ++i)
    {
        AnimatedCycleNode * root = 0;
        if(found[i])
        {
            root = createNodesFromPlan(plans[i], g);
        }
        else
        {
            InbetweenEdge * ie = createClosedEdge(vac, cycles[i], candidates, faceIsFirst);
            if(ie)
                root = createSelfLoopNode(ie, true);
        }

        if(!root)
            IFEXT_FAIL(QObject::tr("Internal error: could not create an animated cycle."));
        animatedCycles << AnimatedCycle(root);
    }

    // Create the inbetween face
    QSet<KeyFace*> beforeFaces;
    QSet<KeyFace*> afterFaces;
    if(faceIsFirst)
        beforeFaces << face;
    else
        afterFaces << face;
    InbetweenFace * inbetweenFace = vac->newInbetweenFace(animatedCycles, beforeFaces, afterFaces);
    inbetweenFace->setColor(face->color());

    return inbetweenFace;
}

#undef IFEXT_FAIL

// Create an inbetween face between each face of the first frame and a face of
// the second frame. Returns true if at least one has been created.
bool inbetweenSelectedFaces(VAC * vac, const QList<KeyFace*> & faces1, const QList<KeyFace*> & faces2)
{
    // Faces of the second frame which are not yet connected to a face of the first frame
    QList<KeyFace*> remaining2 = faces2;

    int numCreated = 0;
    QStringList problems;
    QStringList notes;

    // A face which splits into several faces, or several faces which merge into one: they touch at vertices, and one
    // inbetween face goes from the face to all the others (a face and the faces of the other frame, not two by two)
    if(faces1.size() != faces2.size() && (faces1.size() == 1 || faces2.size() == 1))
    {
        QString error;
        QStringList groupNotes;
        if(inbetweenFaceSets(vac, faces1, faces2, &error, &groupNotes))
        {
            if(!groupNotes.isEmpty())
                showMessage(groupNotes.join("\n\n"));
            return true;
        }
        notes << QObject::tr("The selected faces could not be connected all together by one inbetween face (%1). "
                             "They are connected two by two instead.").arg(error);
    }

    foreach(KeyFace * f1, faces1)
    {
        bool connected = false;
        QString firstError;

        // The faces which have as many boundary cycles come first: two faces which do not have the same
        // number of cycles are connected (ignoring the cycles left over) only if there is nothing better
        const int numCycles1 = cyclesOf(f1).size();
        QList<KeyFace*> candidates = remaining2;
        std::stable_sort(candidates.begin(), candidates.end(), [numCycles1](KeyFace * a, KeyFace * b) {
            return std::abs(cyclesOf(a).size() - numCycles1) < std::abs(cyclesOf(b).size() - numCycles1);
        });

        foreach(KeyFace * f2, candidates)
        {
            QString error;
            QStringList faceNotes;
            if(inbetweenFaces(vac, f1, f2, &error, &faceNotes))
            {
                remaining2.removeAll(f2);
                ++numCreated;
                connected = true;
                foreach(const QString & note, faceNotes)
                    notes << note;
                break;
            }
            if(firstError.isEmpty())
                firstError = error;
        }

        if(!connected)
        {
            if(firstError.isEmpty())
                firstError = QObject::tr("There is no face left to connect it to in the other frame.");
            problems << firstError;
        }
    }

    QString message;
    if(!problems.isEmpty())
    {
        if(faces1.size() == 1 && faces2.size() == 1)
        {
            message = problems.first();
        }
        else
        {
            message = QObject::tr("%1 of the %2 selected faces could not be connected. Reason for the first one:\n\n%3")
                    .arg(problems.size()).arg(faces1.size()).arg(problems.first());
        }
    }
    if(!notes.isEmpty())
    {
        if(!message.isEmpty())
            message += "\n\n";
        message += notes.join("\n\n");
    }
    if(!message.isEmpty())
        showMessage(message);

    return numCreated > 0;
}

// -------------------------------- Holes ------------------------------------
//
// A hole of an inbetween face is one more animated cycle, going around the hole at
// all times of its life. Like the outer boundary, it is a ring of inbetween open
// edges, a single inbetween closed edge, or a single inbetween vertex (a hole which
// is a point), and, as for the key faces, it does not matter in which direction it
// is oriented.
//
// The boundary of a hole may go through keyframes: it is then made of chains of
// inbetween cells  ie_1 - key cell - ie_2 - ...  exactly like the cells which go from
// a face to another frame, and it is put together by the same functions
// (composeChains(), createNodesFromPlan()).
//
// A hole does not have to live as long as the face. If it starts after the face
// does, or stops before it, the face is cut by a keyframe at that time (the command
// "Keyframe" of VPaint, VAC::keyframe_), and the hole goes to the piece of the face
// which lives exactly as long as the hole. The key face which is created by the cut
// gets the boundary of the hole as one of its cycles: the hole is there at its first
// and at its last frame (it goes to the key cycle, as an inbetween face goes to key
// edges without any face), and it is gone outside of its life.

// Convert samples to plain data
std::vector<Pt> toPoints(const QList<Eigen::Vector2d> & samples)
{
    std::vector<Pt> res;
    for(int i=0; i<samples.size(); ++i)
        res.push_back(Pt(samples[i][0], samples[i][1]));
    return res;
}

double maxAbsArea(InbetweenFace * face, const Time & time)
{
    double res = 0;
    const QList< QList<Eigen::Vector2d> > sampling = face->getSampling(time);
    for(int i=0; i<sampling.size(); ++i)
        res = std::max(res, std::fabs(signedArea(toPoints(sampling[i]))));
    return res;
}

QString timeText(const Time & time)
{
    return QString::number(time.floatTime());
}

// The holes to add together: they all live from `first` to `last`
struct HoleSet
{
    QList<AnimatedCycle> cycles;
    QList<Cycle> firsts;   // for each hole, the key cycle it has at `first` (invalid if unknown)
    QList<Cycle> lasts;    // ... and at `last`
    Time first;
    Time last;
};

// The key cycle which a hole made by the plan has at its first frame, or at its last one if `atEnd`.
// It is a cycle of the key cells at that time, which the cell chains of the plan start from (or end
// with); invalid if it can not be made.
Cycle keyCycleOfPlan(const CyclePlan & plan, const Gathered & g, bool atEnd)
{
    switch(plan.kind)
    {
    case CyclePlan::ClosedEdgeNode:
    {
        if(plan.index < 0 || plan.index >= g.closedEdges.size() || g.closedEdges[plan.index].links.isEmpty())
            return Cycle();
        const EdgeChain & chain = g.closedEdges[plan.index];
        return atEnd ? chain.links.last()->afterCycle() : chain.links.first()->beforeCycle();
    }
    case CyclePlan::SteinerVertex:
    {
        if(plan.index < 0 || plan.index >= g.vertexLinks.size() || g.vertexLinks[plan.index].isEmpty())
            return Cycle();
        const QList<InbetweenVertex*> & chain = g.vertexLinks[plan.index];
        return Cycle(atEnd ? chain.last()->afterVertex() : chain.first()->beforeVertex());
    }
    case CyclePlan::OpenRing:
    {
        // The paths of the edges of the ring at that time, one after the other. As in
        // createRingNodes(), a path is traversed in its own direction if the ring goes
        // along the edge (step.side, for the first link of the chain).
        QList<KeyHalfedge> halfedges;
        for(std::size_t j = 0; j < plan.steps.size(); ++j)
        {
            const Step & step = plan.steps[j];
            if(step.edge < 0 || step.edge >= g.openEdges.size() || g.openEdges[step.edge].links.isEmpty())
                return Cycle();
            const EdgeChain & chain = g.openEdges[step.edge];
            const int k = atEnd ? chain.links.size() - 1 : 0;
            const bool along = step.side ? chain.rel[k] : !chain.rel[k];
            const Path path = atEnd ? chain.links[k]->afterPath() : chain.links[k]->beforePath();
            if(path.type() != Path::OpenHalfedgeList || path.size() < 1)
                return Cycle();
            const int n = path.size();
            for(int i=0; i<n; ++i)
            {
                const KeyHalfedge h = along ? path[i] : path[n - 1 - i];
                halfedges << KeyHalfedge(h.edge, along ? h.side : !h.side);
            }
        }
        return Cycle(halfedges);
    }
    case CyclePlan::LayeredRing:
    case CyclePlan::StagedCycle:
        break;   // (only for faces: the holes are made of chains)
    }
    return Cycle();
}

// Holes defined by selected inbetween edges and vertices. They may go through
// intermediate keyframes, but all of them must live from the same first keyframe
// to the same last keyframe.
bool holesFromCells(const QList<InbetweenEdge*> & edges,
                    const QList<InbetweenVertex*> & vertices,
                    HoleSet & set,
                    QString & error)
{
    // Inbetween vertices which end an open edge belong to a loop. The other ones are point holes.
    QSet<InbetweenVertex*> usedVertices;
    foreach(InbetweenEdge * ie, edges)
    {
        if(ie->isClosed())
            continue;
        const AnimatedVertex s = ie->startAnimatedVertex();
        for(int i=0; i<s.size(); ++i)
            usedVertices << s[i];
        const AnimatedVertex e = ie->endAnimatedVertex();
        for(int i=0; i<e.size(); ++i)
            usedVertices << e[i];
    }
    QList<InbetweenVertex*> points;
    foreach(InbetweenVertex * iv, vertices)
    {
        if(!usedVertices.contains(iv))
            points << iv;
    }
    if(edges.isEmpty() && points.isEmpty())
    {
        error = QObject::tr("Nothing to make a hole of.");
        return false;
    }

    // The keyframes met, from the first one to the last one
    QList<Time> times;
    foreach(InbetweenEdge * ie, edges)
        times << ie->beforeTime() << ie->afterTime();
    foreach(InbetweenVertex * iv, points)
        times << iv->beforeTime() << iv->afterTime();
    std::sort(times.begin(), times.end(), [](const Time & a, const Time & b) { return a < b; });
    QList<Time> ranks;
    foreach(const Time & t, times)
    {
        if(ranks.isEmpty() || !(ranks.last() == t))
            ranks << t;
    }

    // Chains of cells from the first keyframe to the last one
    RawCells raw;
    makeRawCells(edges, points, ranks, false, raw);
    Gathered g;
    composeGathered(raw, ranks.size() - 1, g);
    if(g.truncated)
    {
        error = QObject::tr("The selected inbetween cells can be linked in too many ways through the "
                            "keyframes. Select the cells of one hole only.");
        return false;
    }

    // Every selected cell must belong to a chain
    QSet<Cell*> linked;
    foreach(const EdgeChain & chain, g.openEdges)
    {
        foreach(InbetweenEdge * ie, chain.links)
            linked << ie;
    }
    foreach(const EdgeChain & chain, g.closedEdges)
    {
        foreach(InbetweenEdge * ie, chain.links)
            linked << ie;
    }
    foreach(const QList<InbetweenVertex*> & chain, g.vertexLinks)
    {
        foreach(InbetweenVertex * iv, chain)
            linked << iv;
    }
    QList<InbetweenCell*> unlinked;
    foreach(InbetweenEdge * ie, edges)
    {
        if(!linked.contains(ie))
            unlinked << ie;
    }
    foreach(InbetweenVertex * iv, points)
    {
        if(!linked.contains(iv))
            unlinked << iv;
    }
    if(!unlinked.isEmpty())
    {
        error = QObject::tr("The selected inbetween cell (ID %1) is not part of a chain of cells going from the "
                            "first keyframe (time %2) to the last keyframe (time %3) of the selection, through "
                            "the key cells between them. All the cells of a hole must be selected, in every "
                            "interval between keyframes. To make holes which do not live the same time, "
                            "add them one after the other.")
                .arg(unlinked.first()->id()).arg(timeText(ranks.first())).arg(timeText(ranks.last()));
        return false;
    }

    // Closed inbetween edges are holes on their own, vertices are point holes, open edges must form loops
    std::vector<CyclePlan> plans;
    if(!g.input.openEdges.empty())
    {
        std::vector<EdgeEnds> ends;
        for(std::size_t i = 0; i < g.input.openEdges.size(); ++i)
        {
            EdgeEnds e;
            e.start = g.input.openEdges[i].start;
            e.end = g.input.openEdges[i].end;
            ends.push_back(e);
        }
        const LoopsResult loops = traceLoops(ends);
        if(!loops.ok)
        {
            error = QObject::tr("The selected inbetween edges do not form closed loops: "
                                "the inbetween edge (ID %1) has an end which is not shared with exactly one "
                                "other selected edge. Select all the edges around the hole.")
                    .arg(g.openEdges[loops.badEdge].links.first()->id());
            return false;
        }
        for(std::size_t i = 0; i < loops.loops.size(); ++i)
        {
            CyclePlan plan;
            plan.kind = CyclePlan::OpenRing;
            plan.steps = loops.loops[i];
            plans.push_back(plan);
        }
    }
    for(std::size_t i = 0; i < g.input.closedEdges.size(); ++i)
    {
        CyclePlan plan;
        plan.kind = CyclePlan::ClosedEdgeNode;
        plan.index = static_cast<int>(i);
        plan.side = true;
        plans.push_back(plan);
    }
    for(std::size_t i = 0; i < g.input.vertexLinks.size(); ++i)
    {
        CyclePlan plan;
        plan.kind = CyclePlan::SteinerVertex;
        plan.index = static_cast<int>(i);
        plans.push_back(plan);
    }

    for(std::size_t i = 0; i < plans.size(); ++i)
    {
        AnimatedCycleNode * root = createNodesFromPlan(plans[i], g);
        if(!root)
        {
            error = QObject::tr("Internal error: could not create an animated cycle.");
            return false;
        }
        set.cycles << AnimatedCycle(root);
        set.firsts << keyCycleOfPlan(plans[i], g, false);
        set.lasts << keyCycleOfPlan(plans[i], g, true);
    }
    set.first = ranks.first();
    set.last = ranks.last();

    if(set.cycles.isEmpty())
    {
        error = QObject::tr("Nothing to make a hole of.");
        return false;
    }
    return true;
}

// The cycle of the key face which encloses the largest area: its outer boundary.
// Invalid unless there is exactly one key face.
Cycle outerCycleOfKeyFaces(const QSet<KeyFace*> & faces)
{
    KeyFace * face = 0;
    int num = 0;
    foreach(KeyFace * f, faces)
    {
        face = f;
        ++num;
    }
    if(num != 1)
        return Cycle();

    const QList<Cycle> cycles = cyclesOf(face);
    Cycle best;
    double bestArea = -1;
    for(int i=0; i<cycles.size(); ++i)
    {
        const double area = std::fabs(signedArea(sampleForAlignment(cycles[i])));
        if(area > bestArea)
        {
            bestArea = area;
            best = cycles[i];
        }
    }
    return best;
}

// Hole defined by an inbetween face lying inside another one: its outer boundary.
// `ref` is a time at which both faces exist.
bool holeFromFace(InbetweenFace * outer, InbetweenFace * inner, const Time & ref,
                  HoleSet & set, QString & error)
{
    if(inner->beforeTime() < outer->beforeTime() || outer->afterTime() < inner->afterTime())
    {
        error = QObject::tr("The inner inbetween face (from time %1 to time %2) must not live longer than "
                            "the outer one (from time %3 to time %4): a hole can not live longer than its face.")
                .arg(timeText(inner->beforeTime())).arg(timeText(inner->afterTime()))
                .arg(timeText(outer->beforeTime())).arg(timeText(outer->afterTime()));
        return false;
    }
    const int num = inner->numAnimatedCycles();
    if(num == 0)
    {
        error = QObject::tr("The inner inbetween face has no boundary.");
        return false;
    }

    // The outer boundary of the inner face is its cycle enclosing the largest area
    int best = 0;
    if(num > 1)
    {
        if(!inner->exists(ref))
        {
            error = QObject::tr("Move the timeline to a time where both inbetween faces exist.");
            return false;
        }
        double bestArea = -1;
        for(int k=0; k<num; ++k)
        {
            AnimatedCycle cycle = inner->animatedCycle(k);
            QList<Eigen::Vector2d> samples;
            cycle.sample(ref, samples);
            const double area = std::fabs(signedArea(toPoints(samples)));
            if(area > bestArea)
            {
                bestArea = area;
                best = k;
            }
        }
    }
    set.cycles << inner->animatedCycle(best);
    set.firsts << outerCycleOfKeyFaces(inner->beforeFaces());
    set.lasts << outerCycleOfKeyFaces(inner->afterFaces());
    set.first = inner->beforeTime();
    set.last = inner->afterTime();
    return true;
}

// Are most of a few points of the polygon inside the face at that time?
bool mostlyInside(InbetweenFace * face, const std::vector<Pt> & points, const Time & time)
{
    if(!face->exists(time) || points.size() < 3)
        return false;

    std::vector< std::vector<Pt> > polygons;
    const QList< QList<Eigen::Vector2d> > sampling = face->getSampling(time);
    for(int i=0; i<sampling.size(); ++i)
        polygons.push_back(toPoints(sampling[i]));

    int numInside = 0;
    const int numTests = 3;
    for(int i=0; i<numTests; ++i)
    {
        if(insideEvenOdd(polygons, points[(i * points.size()) / numTests]))
            ++numInside;
    }
    return numInside * 2 >= numTests;
}

// Check that a hole is new, and lies inside the face at the time `ref` (a time at
// which both the face and the hole exist)
bool checkHole(InbetweenFace * outer, const AnimatedCycle & hole, const Time & ref, QString & error)
{
    const CellSet cells = hole.cells();
    for(int k=0; k<outer->numAnimatedCycles(); ++k)
    {
        if(outer->animatedCycle(k).cells() == cells)
        {
            error = QObject::tr("The inbetween face already has this hole.");
            return false;
        }
    }

    // Sampling also checks that the animated cycle is valid
    AnimatedCycle cycle = hole;
    QList<Eigen::Vector2d> samples;
    cycle.sample(ref, samples);
    if(samples.size() < 3)
    {
        error = QObject::tr("The boundary of the hole could not be sampled: "
                            "the selected inbetween cells do not form a valid cycle.");
        return false;
    }
    if(!mostlyInside(outer, toPoints(samples), ref))
    {
        error = QObject::tr("The hole is not inside the inbetween face (at time %1).").arg(timeText(ref));
        return false;
    }
    return true;
}

// The face is going to be cut at `time` and the key face there will get the cycle `key`:
// it must lie inside the face at that time too
bool checkKeyCycle(InbetweenFace * outer, const Cycle & key, const Time & time, QString & error)
{
    if(!key.isValid())
    {
        error = QObject::tr("Internal error: the key cells of the hole at time %1 do not form a cycle.")
                .arg(timeText(time));
        return false;
    }
    if(!mostlyInside(outer, sampleForAlignment(key), time))
    {
        error = QObject::tr("The hole is not inside the inbetween face at time %1 (a keyframe of the hole).")
                .arg(timeText(time));
        return false;
    }
    return true;
}

// Cutting the face by a keyframe replaces the inbetween cells of its boundary which live at that
// time, and the cells which share them: a hole made of the same inbetween cells would be left
// with cells which do not exist anymore.
bool sharesInbetweenCell(InbetweenFace * outer, const AnimatedCycle & hole, int & id)
{
    const CellSet cells = hole.cells();
    for(int k=0; k<outer->numAnimatedCycles(); ++k)
    {
        const CellSet boundary = outer->animatedCycle(k).cells();
        foreach(Cell * c, cells)
        {
            if(c->toInbetweenCell() && boundary.contains(c))
            {
                id = c->id();
                return true;
            }
        }
    }
    return false;
}

// ----------------------------- Entry point ---------------------------------

enum Outcome
{
    NotHandled,   // nothing to do with faces: let the original code deal with the selection
    Done,         // something has been created
    Failed        // we understood what was asked, but could not do it (the user has been told why)
};

// Adds the holes to `outer`, after cutting it by keyframes if the holes do not live as long as it
// does (defined after the depth of the faces, which the pieces of the face keep)
Outcome applyHoles(VAC * vac, InbetweenFace * outer, const HoleSet & set, int layerIndex);

Outcome addHoles(VAC * vac,
                 const QList<InbetweenFace*> & faces,
                 const QList<InbetweenEdge*> & edges,
                 const QList<InbetweenVertex*> & vertices,
                 int layerIndex)
{
    const Time now = global()->activeTime();
    QString error;
    InbetweenFace * outer = 0;
    HoleSet set;

    if(faces.size() == 1 && !(edges.isEmpty() && vertices.isEmpty()))
    {
        outer = faces[0];
        if(!holesFromCells(edges, vertices, set, error))
        {
            showMessage(error);
            return Failed;
        }
    }
    else if(faces.size() == 2 && edges.isEmpty() && vertices.isEmpty())
    {
        // A time at which both faces exist: now, or the middle of the time they have in common
        Time both = now;
        if(!faces[0]->exists(both) || !faces[1]->exists(both))
        {
            const Time from = (faces[0]->beforeTime() < faces[1]->beforeTime()) ?
                        faces[1]->beforeTime() : faces[0]->beforeTime();
            const Time to = (faces[0]->afterTime() < faces[1]->afterTime()) ?
                        faces[0]->afterTime() : faces[1]->afterTime();
            if(!(from < to))
            {
                showMessage(QObject::tr("The two inbetween faces never exist at the same time: "
                                        "the bigger one is the face, the smaller one is the hole."));
                return Failed;
            }
            both = Time((from.floatTime() + to.floatTime()) / 2.0);
        }
        outer = faces[0];
        InbetweenFace * inner = faces[1];
        if(maxAbsArea(inner, both) > maxAbsArea(outer, both))
            std::swap(outer, inner);
        if(!holeFromFace(outer, inner, both, set, error))
        {
            showMessage(error);
            return Failed;
        }
    }
    else
    {
        showMessage(QObject::tr("To make holes in an inbetween face, select this face and, inside it, "
                                "inbetween vertices (point holes), inbetween closed edges, or inbetween "
                                "edges forming a loop. Or select two inbetween faces, one inside the other."));
        return Failed;
    }

    // A hole can not live longer than its face
    if(set.first < outer->beforeTime() || outer->afterTime() < set.last)
    {
        showMessage(QObject::tr("The hole lives from time %1 to time %2, but the inbetween face only from "
                                "time %3 to time %4: a hole can not live longer than its face.")
                    .arg(timeText(set.first)).arg(timeText(set.last))
                    .arg(timeText(outer->beforeTime())).arg(timeText(outer->afterTime())));
        return Failed;
    }

    // If it lives less, the face is cut by keyframes where the hole starts and where it stops
    const bool cutFirst = outer->beforeTime() < set.first;
    const bool cutLast = set.last < outer->afterTime();

    // Where the hole is compared with the face: now if the hole exists then, or else in the middle of its life
    const Time ref = (set.first < now && now < set.last) ?
                now : Time((set.first.floatTime() + set.last.floatTime()) / 2.0);

    // Everything is checked before the complex is changed
    for(int k=0; k<set.cycles.size(); ++k)
    {
        if(!checkHole(outer, set.cycles[k], ref, error))
        {
            showMessage(error);
            return Failed;
        }
        for(int j=0; j<k; ++j)
        {
            if(set.cycles[j].cells() == set.cycles[k].cells())
            {
                showMessage(QObject::tr("The same hole is selected twice."));
                return Failed;
            }
        }
        if(cutFirst || cutLast)
        {
            int id = -1;
            if(sharesInbetweenCell(outer, set.cycles[k], id))
            {
                showMessage(QObject::tr("The hole lives only during a part of the life of the inbetween face, so "
                                        "the face has to be cut by keyframes, but the hole shares an inbetween "
                                        "cell (ID %1) with the boundary of the face. Keyframe the face yourself "
                                        "first, or use cells which are not part of its boundary.").arg(id));
                return Failed;
            }
        }
        if(cutFirst && !checkKeyCycle(outer, set.firsts[k], set.first, error))
        {
            showMessage(error);
            return Failed;
        }
        if(cutLast && !checkKeyCycle(outer, set.lasts[k], set.last, error))
        {
            showMessage(error);
            return Failed;
        }
    }

    return applyHoles(vac, outer, set, layerIndex);
}

Outcome faceInbetweens(VAC * vac,
                       const QList<KeyFace*> & faces1, const QList<KeyFace*> & faces2,
                       const QList<KeyCell*> & list1, const QList<KeyCell*> & list2)
{
    // The cells of each frame: the faces, and the key vertices and key edges (open or closed) which go with them
    CellGroup group1, group2;
    group1.faces = faces1;
    group2.faces = faces2;
    foreach(KeyCell * k, list1)
    {
        if(!k->toKeyFace())
            group1.others << k;
    }
    foreach(KeyCell * k, list2)
    {
        if(!k->toKeyFace())
            group2.others << k;
    }

    // Face <-> Face
    if(!faces1.isEmpty() && !faces2.isEmpty())
    {
        QStringList notes;
        if(!group1.others.isEmpty() || !group2.others.isEmpty())
        {
            // With vertices and edges: all the cells selected in a frame go together (a face which splits into faces
            // and strokes...). If they can not, the faces alone are connected, as if they were the only ones selected.
            QString error;
            QStringList groupNotes;
            if(inbetweenGroups(vac, group1, group2, &error, &groupNotes))
            {
                if(!groupNotes.isEmpty())
                    showMessage(groupNotes.join("\n\n"));
                return Done;
            }
            showMessage(QObject::tr("The selected faces, vertices and edges could not be connected all together by one "
                                    "inbetween face (%1). The faces alone are connected instead.").arg(error));
        }
        return inbetweenSelectedFaces(vac, faces1, faces2) ? Done : Failed;
    }

    // Faces <-> Vertex, or Edges, or other faces' cells
    const bool faceIsFirst = !faces1.isEmpty();
    const QList<KeyFace*> & faces = faceIsFirst ? faces1 : faces2;
    const QList<KeyCell*> & others = faceIsFirst ? list2 : list1;
    const CellGroup & faceGroup = faceIsFirst ? group1 : group2;

    if(faces.isEmpty() || others.isEmpty())
    {
        showMessage(QObject::tr("To inbetween a face with a vertex or with edges, select the face "
                                "in one frame, and, in the other frame, one vertex or some consecutive "
                                "edges (the edges of a path or of a loop)."));
        return Failed;
    }

    QString error;
    if(faces.size() == 1 && faceGroup.others.isEmpty())
    {
        // The usual case: one face goes to one vertex, to a path of edges, or to a loop
        if(inbetweenFaceWithCells(vac, faces[0], others, &error))
            return Done;
    }
    // Several faces (a face which splits and collapses), or faces with strokes and points, or edges which branch...
    QString groupError;
    QStringList groupNotes;
    if(inbetweenGroups(vac, group1, group2, &groupError, &groupNotes))
    {
        if(!groupNotes.isEmpty())
            showMessage(groupNotes.join("\n\n"));
        return Done;
    }
    showMessage(error.isEmpty() ? groupError : error);
    return Failed;
}

// ------------------- Inbetween open edge: ends of the paths ------------------
//
// Two key open edges (or two paths of consecutive key open edges, one in each
// of two frames): the inbetween open edge is created as the original code does
// it, except for the direction in which the second path is used. The original
// guesses it from the tangents of the edges (and the setting "inverse
// direction"), which flips the inbetween edge when the guess is wrong. Here, the
// ends of the paths decide, see orientationFromLinks() and orientationFromHint():
//   - one end vertex selected in each frame: they are connected to each other
//     (an inbetween vertex is created if there is none yet);
//   - otherwise, the inbetween vertices which already connect the ends of the
//     paths (possibly through key vertices of intermediate frames);
//   - otherwise, nothing is done: the original code handles the selection.

// The inbetween vertices which go out of a key vertex, by increasing id
class VertexSteps
{
public:
    std::vector<VertexStep> operator()(int vertexId)
    {
        std::vector<VertexStep> res;
        KeyVertex * v = vertices_.value(vertexId, 0);
        if(!v)
            return res;
        QMap<int, InbetweenVertex*> sorted;
        foreach(Cell * c, v->temporalStarAfter())
        {
            InbetweenVertex * iv = c->toInbetweenVertex();
            if(iv && iv->beforeVertex() == v && iv->afterVertex())
                sorted[iv->id()] = iv;
        }
        foreach(InbetweenVertex * iv, sorted)
        {
            KeyVertex * w = iv->afterVertex();
            vertices_[w->id()] = w;
            inbetweenVertices_[iv->id()] = iv;
            VertexStep step;
            step.inbetweenVertex = iv->id();
            step.to = w->id();
            res.push_back(step);
        }
        return res;
    }

    // The chain of existing inbetween vertices from v1 to v2 (v1 is the earlier one); empty if none
    InbetweenVertexList chain(KeyVertex * v1, KeyVertex * v2)
    {
        vertices_[v1->id()] = v1;
        const std::vector<int> ids = shortestVertexChain(*this, v1->id(), v2->id());
        InbetweenVertexList res;
        for(std::size_t i = 0; i < ids.size(); ++i)
            res << inbetweenVertices_.value(ids[i], 0);
        return res;
    }

private:
    QMap<int, KeyVertex*> vertices_;
    QMap<int, InbetweenVertex*> inbetweenVertices_;
};

// As findOrCreateAnimatedVertex() in VAC.cpp: reuse the existing inbetween vertices, or create one
AnimatedVertex findOrCreateAnimatedVertexExt(VAC * vac, VertexSteps & steps, KeyVertex * v1, KeyVertex * v2)
{
    InbetweenVertexList list = steps.chain(v1, v2);
    if(list.isEmpty())
        list << vac->newInbetweenVertex(v1, v2);
    return AnimatedVertex(list);
}

// The key open edge, or the consecutive key open edges, of one frame, as a path
bool openPathOfEdges(const QList<KeyEdge*> & edges, Path & path)
{
    if(edges.size() == 1)
    {
        if(edges[0]->isClosed())
            return false;
        path = Path(QList<KeyHalfedge>() << KeyHalfedge(edges[0], true));
    }
    else
    {
        KeyEdgeSet set;
        foreach(KeyEdge * e, edges)
            set << e;
        const ProperPath properPath(set);
        if(!properPath.isValid())
            return false;
        QList<KeyHalfedge> list;
        for(int i=0; i<properPath.size(); ++i)
            list << properPath[i];
        path = Path(list);
    }
    return path.isValid() && path.startVertex() != path.endVertex();
}

// ------------ Inbetween without faces: closed curves, strokes, edges which branch ------------
//
// The original code inbetweens a closed edge (or a loop of edges) with another closed edge (or loop), and a path of
// open edges with another path. A closed curve and a stroke are refused ("you tried to inbetween a closed curve to an
// open path"), and so are edges which branch. Here a stroke is a closed curve as well, the one a face gets for the
// strokes inside of it: it goes along every edge forth and back (the edges e1 e2 e3 of a path make the walk
// e1 e2 e3 e3' e2' e1', where e' is e gone along backwards). The cells selected in a frame are cut in such curves (see
// cyclesOfCellSet(): a closed edge, a loop, the walk along each set of strokes which touch each other), those of the
// first frame are paired with those of the second frame by kind and shape, and a closed inbetween edge goes from each
// curve to its partner: the one createClosedEdge() makes for the boundary of a face, which chooses the direction and
// the point from which the two curves are matched. So a closed edge goes to one open edge, or to the walk along
// several of them (a path, a tree), and the other way round; the second frame may be before the first one.

enum SideShape
{
    SideCurve,    // a closed edge, or a loop: one edge which closes on itself, or consecutive edges which make a loop
    SidePath,     // a stroke: one open edge, or consecutive open edges which make a path
    SideOther     // edges which branch, edges which are not connected, closed edges together with strokes...
};

SideShape shapeOfEdges(const QList<KeyEdge*> & edges)
{
    if(edges.size() == 1)
    {
        KeyEdge * e = edges[0];
        return (e->isClosed() || e->startVertex() == e->endVertex()) ? SideCurve : SidePath;
    }
    KeyEdgeSet set;
    foreach(KeyEdge * e, edges)
        set << e;
    if(ProperCycle(set).isValid())
        return SideCurve;
    if(ProperPath(set).isValid())
        return SidePath;
    return SideOther;
}

enum CurveKind
{
    KindPoint,    // a single vertex
    KindCurve,    // a closed edge, or a loop of edges (every edge is gone along once)
    KindStroke    // strokes (every edge is gone along in both directions)
};

CurveKind kindOfCycle(const Cycle & c)
{
    if(c.type() == Cycle::SingleVertex)
        return KindPoint;
    if(c.type() != Cycle::OpenHalfedgeList)
        return KindCurve;
    QMap<int, int> numSides;
    for(int i=0; i<c.size(); ++i)
    {
        const KeyHalfedge h = c[i];
        numSides[h.edge->id()] |= h.side ? 1 : 2;
    }
    foreach(int sides, numSides)
    {
        if(sides != 3)
            return KindCurve;
    }
    return KindStroke;
}

// The key edges of a cycle (each one once)
QList<KeyEdge*> keyEdgesOfCycle(const Cycle & c)
{
    QList<KeyEdge*> res;
    if(c.type() == Cycle::ClosedHalfedge)
    {
        const KeyHalfedge h = c.closedHalfedge();
        res << h.edge;
    }
    else if(c.type() == Cycle::OpenHalfedgeList)
    {
        for(int i=0; i<c.size(); ++i)
        {
            const KeyHalfedge h = c[i];
            if(!res.contains(h.edge))
                res << h.edge;
        }
    }
    return res;
}

// A loop of strokes has a walk on each side of it (see cyclesOfCellSet()): the same curve in both directions. Only the
// first one is kept.
void dropReverseTwins(QList<Cycle> & cycles)
{
    for(int i=0; i<cycles.size(); ++i)
    {
        if(cycles[i].type() != Cycle::OpenHalfedgeList || kindOfCycle(cycles[i]) != KindCurve)
            continue;
        for(int j=i+1; j<cycles.size(); )
        {
            bool twin = (cycles[j].type() == Cycle::OpenHalfedgeList && cycles[j].size() == cycles[i].size());
            for(int a=0; twin && a<cycles[i].size(); ++a)
            {
                const KeyHalfedge h = cycles[i][a];
                bool found = false;
                for(int b=0; b<cycles[j].size() && !found; ++b)
                {
                    const KeyHalfedge g = cycles[j][b];
                    found = (g.edge == h.edge && g.side != h.side);
                }
                twin = found;
            }
            if(twin)
                cycles.removeAt(j);
            else
                ++j;
        }
    }
}

// A closed curve, or strokes, of a frame, in words
QString describeCurve(const Cycle & c)
{
    switch(c.type())
    {
    case Cycle::SingleVertex:
        return QObject::tr("a point (vertex ID %1)").arg(c.singleVertex()->id());
    case Cycle::ClosedHalfedge:
        return QObject::tr("a closed curve (edge ID %1)").arg(c.closedHalfedge().edge->id());
    case Cycle::OpenHalfedgeList:
    {
        QStringList ids;
        const QList<KeyEdge*> edges = keyEdgesOfCycle(c);
        foreach(KeyEdge * e, edges)
            ids << QString::number(e->id());
        const QString list = limitedJoin(ids, QString(", "), 6);
        if(kindOfCycle(c) == KindStroke)
            return QObject::tr("strokes (edge IDs %1)").arg(list);
        return QObject::tr("a loop of %1 edges (edge IDs %2)").arg(c.size()).arg(list);
    }
    case Cycle::Invalid:
        break;
    }
    return QObject::tr("an invalid cycle");
}

// Is there already a closed inbetween edge from the edges of the curve c1 (in the first frame) to the edges of c2?
bool curvesAlreadyConnected(const Cycle & c1, const Cycle & c2)
{
    const QList<KeyEdge*> edges1 = keyEdgesOfCycle(c1);
    const QList<KeyEdge*> edges2 = keyEdgesOfCycle(c2);
    foreach(KeyEdge * e1, edges1)
    {
        const CellSet star = e1->temporalStarAfter();
        foreach(Cell * c, star)
        {
            InbetweenEdge * ie = c->toInbetweenEdge();
            if(!ie || !ie->isClosed())
                continue;
            const KeyCellSet after = ie->afterCells();
            foreach(KeyEdge * e2, edges2)
            {
                if(after.contains(static_cast<KeyCell*>(e2)))
                    return true;
            }
        }
    }
    return false;
}

// A closed inbetween edge from each closed curve (or walk along strokes) of the key cells of the first frame to one of
// the key cells of the second frame (key vertices and key edges, open or closed, with no face)
Outcome curveInbetweens(VAC * vac, const QList<KeyCell*> & list1, const QList<KeyCell*> & list2)
{
    CellGroup group[2];
    group[0].others = list1;
    group[1].others = list2;

    QList<Cycle> cycles[2];
    for(int k=0; k<2; ++k)
    {
        QString why;
        if(!cyclesOfCellSet(group[k], cycles[k], why))
        {
            showMessage(why);
            return Failed;
        }
        dropReverseTwins(cycles[k]);
    }
    const int n1 = cycles[0].size();
    const int n2 = cycles[1].size();
    if(n1 == 0 || n2 == 0)
    {
        showMessage(QObject::tr("The selected cells have no closed curve or stroke to inbetween."));
        return Failed;
    }

    // Pair them: curves with curves, strokes with strokes, then the most similar in size and position. When there are
    // not as many on both sides, the ones left over are ignored (and the user is told).
    std::vector<Shape> shapes1, shapes2;
    std::vector<CurveKind> kinds1, kinds2;
    for(int i=0; i<n1; ++i)
    {
        shapes1.push_back(shapeOf(sampleForAlignment(cycles[0][i])));
        kinds1.push_back(kindOfCycle(cycles[0][i]));
    }
    for(int j=0; j<n2; ++j)
    {
        shapes2.push_back(shapeOf(sampleForAlignment(cycles[1][j])));
        kinds2.push_back(kindOfCycle(cycles[1][j]));
    }
    std::vector< std::vector<double> > cost(n1, std::vector<double>(n2, 0.0));
    for(int i=0; i<n1; ++i)
    {
        for(int j=0; j<n2; ++j)
        {
            double penalty = 0.0;
            if(kinds1[i] != kinds2[j])
                penalty = (kinds1[i] == KindPoint || kinds2[j] == KindPoint) ? 6.0 : 2.0;
            cost[i][j] = penalty + shapeDistance(shapes1[i], shapes2[j]);
        }
    }
    const std::vector<int> partner = (n1 == n2) ? assignMinCost(cost) : assignRect(cost, static_cast<std::size_t>(n2));

    QStringList notes;
    if(n1 != n2)
    {
        std::vector<char> taken(n2, 0);
        for(int i=0; i<n1; ++i)
        {
            if(partner[i] >= 0)
                taken[partner[i]] = 1;
        }
        QStringList left;
        for(int i=0; i<n1 && n1 > n2; ++i)
        {
            if(partner[i] < 0)
                left << describeCurve(cycles[0][i]);
        }
        for(int j=0; j<n2 && n2 > n1; ++j)
        {
            if(!taken[j])
                left << describeCurve(cycles[1][j]);
        }
        notes << QObject::tr("The cells of the first frame make %1 closed curves or sets of strokes, and the cells of the "
                             "second frame make %2 (a closed edge is one, and the strokes which touch each other are one). "
                             "The ones which have no counterpart were ignored: %3.")
                 .arg(n1).arg(n2).arg(limitedJoin(left, QString("; "), 6));
    }

    int numCreated = 0;
    int numConnected = 0;
    for(int i=0; i<n1; ++i)
    {
        const int j = partner[i];
        if(j < 0)
            continue;
        const Cycle & c1 = cycles[0][i];
        const Cycle & c2 = cycles[1][j];
        if(c1.type() == Cycle::SingleVertex && c2.type() == Cycle::SingleVertex)
        {
            notes << QObject::tr("The points (vertex IDs %1 and %2) were not connected: select them alone, and press I.")
                     .arg(c1.singleVertex()->id()).arg(c2.singleVertex()->id());
            continue;
        }
        if(curvesAlreadyConnected(c1, c2))
        {
            ++numConnected;
            continue;
        }
        InbetweenEdge * ie = createClosedEdge(vac, c1, bothDirections(c2), true);
        if(!ie)
            continue;
        const QList<KeyEdge*> firstEdges = keyEdgesOfCycle(c1);
        if(!firstEdges.isEmpty())
            ie->setColor(firstEdges[0]->color());   // as the original code does for two edges
        ++numCreated;
    }

    if(numCreated == 0)
    {
        showMessage(numConnected > 0 ?
                    QObject::tr("These cells are already connected by a closed inbetween edge.") :
                    QObject::tr("Nothing could be connected: select closed edges or open edges (one or several, "
                                "which touch each other) in two different frames."));
        return Failed;
    }
    if(numConnected > 0)
        notes << QObject::tr("%1 of the pairs were already connected by a closed inbetween edge.").arg(numConnected);
    if(!notes.isEmpty())
        showMessage(notes.join("\n\n"));
    return Done;
}

Outcome openEdgeInbetweens(VAC * vac, const QList<KeyCell*> & list1, const QList<KeyCell*> & list2)
{
    QList<KeyEdge*> edges[2];
    QList<KeyVertex*> vertices[2];
    for(int frame=0; frame<2; ++frame)
    {
        foreach(KeyCell * c, frame == 0 ? list1 : list2)
        {
            if(KeyEdge * e = c->toKeyEdge())
                edges[frame] << e;
            else if(KeyVertex * v = c->toKeyVertex())
                vertices[frame] << v;
            else
                return NotHandled;
        }
        if(edges[frame].isEmpty())
            return NotHandled;   // vertices only: original code
    }

    // Two closed curves (closed edges, loops) are inbetweened by the original code, as two paths are below; a closed
    // curve with a stroke, and edges which branch or are not connected, make closed inbetween edges
    const SideShape shape0 = shapeOfEdges(edges[0]);
    const SideShape shape1 = shapeOfEdges(edges[1]);
    if(shape0 == SideCurve && shape1 == SideCurve)
        return NotHandled;
    if(shape0 != SidePath || shape1 != SidePath)
        return curveInbetweens(vac, list1, list2);

    Path path[2];
    if(!openPathOfEdges(edges[0], path[0]) || !openPathOfEdges(edges[1], path[1]))
        return NotHandled;       // other shapes: original code
    KeyVertex * s1 = path[0].startVertex();
    KeyVertex * t1 = path[0].endVertex();
    KeyVertex * s2 = path[1].startVertex();
    KeyVertex * t2 = path[1].endVertex();

    OpenOrientation orientation = OrientUndecided;

    // One vertex selected in each frame: they must be connected to each other
    if(vertices[0].size() == 1 && vertices[1].size() == 1)
    {
        orientation = orientationFromHint(vertices[0][0]->id(), vertices[1][0]->id(),
                                          s1->id(), t1->id(), s2->id(), t2->id());
        if(orientation == OrientUndecided)
        {
            showMessage(QObject::tr("The selected vertices must be ends of the selected edges (or paths): "
                                    "select the vertex to connect at one end of the edges of each frame."));
            return Failed;
        }
    }

    // Otherwise, the inbetween vertices which already exist
    VertexSteps steps;
    if(orientation == OrientUndecided)
    {
        orientation = orientationFromLinks(!steps.chain(s1, s2).isEmpty(), !steps.chain(t1, t2).isEmpty(),
                                           !steps.chain(s1, t2).isEmpty(), !steps.chain(t1, s2).isEmpty());
        if(orientation == OrientUndecided)
            return NotHandled;
    }

    const Path afterPath = (orientation == OrientSame) ? path[1] : path[1].reversed();
    const AnimatedVertex start = findOrCreateAnimatedVertexExt(vac, steps, s1, afterPath.startVertex());
    const AnimatedVertex end = findOrCreateAnimatedVertexExt(vac, steps, t1, afterPath.endVertex());
    InbetweenEdge * edge = vac->newInbetweenEdge(path[0], afterPath, start, end);
    if(edge && edges[0].size() == 1)
        edge->setColor(edges[0][0]->color());   // as the original code for two edges
    return edge ? Done : Failed;
}

// What is selected
struct SelectionInfo
{
    QList<KeyCell*> keyCells;               // all key cells (including the faces)
    QList<KeyFace*> keyFaces;
    QList<InbetweenFace*> faces;
    QList<InbetweenEdge*> edges;
    QList<InbetweenVertex*> vertices;
};

// (sorted by id: the order of VAC::selectedCells() is not deterministic)
SelectionInfo sortSelection(VAC * vac)
{
    QMap<int, Cell*> byId;
    foreach(Cell * c, vac->selectedCells())
        byId[c->id()] = c;

    SelectionInfo s;
    foreach(Cell * c, byId)
    {
        if(KeyCell * k = c->toKeyCell())
        {
            s.keyCells << k;
            if(KeyFace * f = c->toKeyFace())
                s.keyFaces << f;
        }
        else if(InbetweenFace * f = c->toInbetweenFace())
            s.faces << f;
        else if(InbetweenEdge * e = c->toInbetweenEdge())
            s.edges << e;
        else if(InbetweenVertex * v = c->toInbetweenVertex())
            s.vertices << v;
    }
    return s;
}

// Same as at the end of VAC::inbetweenSelection()
void finish(VAC * vac, bool deselect)
{
    if(deselect)
        vac->deselectAll();
    emit vac->needUpdatePicking();
    emit vac->changed();
    emit vac->checkpoint();
}

// "Inbetween selection" (I). Returns NotHandled if the selection has nothing to do
// with faces, in which case nothing has been touched.
Outcome inbetweenSelectionExt(VAC * vac)
{
    const SelectionInfo sel = sortSelection(vac);

    Outcome outcome = NotHandled;

    if(sel.keyCells.isEmpty())
    {
        if(!sel.faces.isEmpty())
        {
            showMessage(QObject::tr("Nothing to inbetween: inbetween faces are already inbetweens. "
                                    "To make holes in an inbetween face, use Add Holes (H)."));
            outcome = Failed;
        }
    }
    else
    {
        // Key cells: find the two frames, as VAC::inbetweenSelection() does
        Time t1 = sel.keyCells[0]->time();
        Time t2;
        bool foundSecondTime = false;
        bool ambiguous = false;
        foreach(KeyCell * k, sel.keyCells)
        {
            if(!foundSecondTime)
            {
                if(k->time() != t1)
                {
                    t2 = k->time();
                    foundSecondTime = true;
                }
            }
            else if(k->time() != t1 && k->time() != t2)
            {
                ambiguous = true;
            }
        }
        if(foundSecondTime && !ambiguous)
        {
            if(t1 > t2)
            {
                const Time aux = t1;
                t1 = t2;
                t2 = aux;
            }
            QList<KeyCell*> list1;
            QList<KeyCell*> list2;
            QList<KeyFace*> faces1;
            QList<KeyFace*> faces2;
            foreach(KeyCell * k, sel.keyCells)
            {
                if(k->time() == t1)
                {
                    list1 << k;
                    if(KeyFace * f = k->toKeyFace())
                        faces1 << f;
                }
                else if(k->time() == t2)
                {
                    list2 << k;
                    if(KeyFace * f = k->toKeyFace())
                        faces2 << f;
                }
            }
            if(!faces1.isEmpty() || !faces2.isEmpty())
                outcome = faceInbetweens(vac, faces1, faces2, list1, list2);
            else
                outcome = openEdgeInbetweens(vac, list1, list2);
        }
    }

    if(outcome == Done)
        finish(vac, true);
    return outcome;
}

// "Add Holes" (H) for inbetween faces: select an inbetween face and, inside it,
// inbetween vertices, closed edges or edges forming loops; or another inbetween face.
// Key faces are left to the original code.
Outcome addHolesExt(VAC * vac, int layerIndex = -1)
{
    const SelectionInfo sel = sortSelection(vac);
    if(!sel.keyFaces.isEmpty() || sel.faces.isEmpty())
        return NotHandled;

    const Outcome outcome = addHoles(vac, sel.faces, sel.edges, sel.vertices, layerIndex);
    if(outcome == Done)
        finish(vac, false);
    return outcome;
}

// "Remove Holes" (Ctrl+H) for inbetween faces: like the original, the cycles which
// contain a selected cell are removed from the selected faces.
Outcome removeHolesExt(VAC * vac)
{
    const SelectionInfo sel = sortSelection(vac);
    if(!sel.keyFaces.isEmpty() || sel.faces.isEmpty())
        return NotHandled;

    int numRemoved = 0;
    foreach(InbetweenFace * face, sel.faces)
    {
        const int n = face->numAnimatedCycles();
        QList<int> toRemove;
        for(int i=0; i<n; ++i)
        {
            const CellSet cells = face->animatedCycle(i).cells();
            foreach(Cell * c, cells)
            {
                if(c->isSelected())
                {
                    toRemove << i;
                    break;
                }
            }
        }
        if(toRemove.isEmpty())
            continue;
        if(toRemove.size() >= n)
        {
            showMessage(QObject::tr("At least one cycle of the face must be preserved"));
            if(numRemoved > 0)
                finish(vac, false);
            return Failed;
        }
        for(int k=toRemove.size()-1; k>=0; --k)   // from the last: indices stay valid
            face->removeCycle(toRemove[k]);
        numRemoved += toRemove.size();
    }

    if(numRemoved == 0)
    {
        showMessage(QObject::tr("To remove holes from an inbetween face, select this face and, with "
                                "Shift, the inbetween edges or vertices around the hole."));
        return Failed;
    }
    finish(vac, false);
    return Done;
}

// ------------------------------ Depth of faces ------------------------------
//
// A box in the top tool bar shows the depth of the selected faces (key faces and
// inbetween faces) and sets it: the larger the number, the closer to the front. The
// stacking order of the layer is then sorted by depth (see reorderByDepth). The
// stacking is what VPaint draws, saves and loads; the numbers themselves are kept
// by this file for the session (see DepthStore), and a face which has no number
// has depth 0 - except an inbetween face, which has the depth of its key faces
// (the largest if they differ), so that inbetweens follow their key faces.

DepthStore & depthStore()
{
    static DepthStore store;
    return store;
}

bool isFaceCell(Cell * c)
{
    return c->toKeyFace() || c->toInbetweenFace();
}

// Depth of a face (key face or inbetween face)
double depthOf(Cell * face, const DepthMap & table)
{
    DepthMap::const_iterator it = table.find(face->id());
    if(it != table.end())
        return it->second;

    if(InbetweenFace * f = face->toInbetweenFace())
    {
        bool found = false;
        double best = 0;
        foreach(KeyCell * k, f->temporalBoundary())
        {
            if(!k->toKeyFace())
                continue;
            DepthMap::const_iterator kit = table.find(k->id());
            const double d = (kit != table.end()) ? kit->second : 0.0;
            if(!found || d > best)
            {
                best = d;
                found = true;
            }
        }
        return found ? best : 0.0;
    }
    return 0.0;
}

// The cells of the layer, from the back to the front
QList<Cell*> stackingOf(VAC * vac)
{
    QList<Cell*> stack;
    const ZOrderedCells & z = vac->zOrdering();
    for(ZOrderedCells::ConstIterator it = z.cbegin(); it != z.cend(); ++it)
        stack << *it;
    return stack;
}

std::vector<int> idsOf(const QList<Cell*> & stack)
{
    std::vector<int> ids;
    ids.reserve(static_cast<std::size_t>(stack.size()));
    foreach(Cell * c, stack)
        ids.push_back(c->id());
    return ids;
}

std::vector<DepthCell> depthCellsOf(const QList<Cell*> & stack, const DepthMap & table)
{
    std::vector<DepthCell> cells;
    cells.reserve(static_cast<std::size_t>(stack.size()));
    foreach(Cell * c, stack)
    {
        DepthCell d;
        d.id = c->id();
        d.isFace = isFaceCell(c);
        d.depth = d.isFace ? depthOf(c, table) : 0.0;
        foreach(Cell * b, c->spatialBoundary())
            d.boundary.push_back(b->id());
        cells.push_back(d);
    }
    return cells;
}

QList<Cell*> selectedFaces(VAC * vac)
{
    const SelectionInfo sel = sortSelection(vac);
    QList<Cell*> faces;
    foreach(KeyFace * f, sel.keyFaces)
        faces << f;
    foreach(InbetweenFace * f, sel.faces)
        faces << f;
    return faces;
}

// The numbers which go with the stacking of the layer as it is now: brings back those of
// an earlier stacking after undo/redo, and forgets those which do not agree with it (see
// DepthStore and validateDepths)
DepthMap & depthsOfLayer(int layerIndex, const QList<Cell*> & stack)
{
    DepthStore & store = depthStore();
    store.sync(layerIndex, idsOf(stack));

    std::vector<int> faceIds;
    foreach(Cell * c, stack)
        if(isFaceCell(c))
            faceIds.push_back(c->id());
    DepthMap & table = store.current(layerIndex);
    validateDepths(table, faceIds);
    return table;
}

// Sets the depth of the selected faces of the layer `layerIndex` and sorts the layer.
// Returns true if the stacking has changed (the checkpoint for undo is then made).
bool setDepthOfSelection(VAC * vac, int layerIndex, double depth)
{
    const QList<Cell*> faces = selectedFaces(vac);
    if(faces.isEmpty())
        return false;

    const QList<Cell*> stack = stackingOf(vac);
    const std::vector<int> before = idsOf(stack);

    // The table of the current state is kept, so that undoing this change brings back
    // the numbers it had
    DepthStore & store = depthStore();
    DepthMap & table = depthsOfLayer(layerIndex, stack);
    store.remember(layerIndex, before);

    foreach(Cell * f, faces)
        table[f->id()] = depth;

    const std::vector<int> order = reorderByDepth(depthCellsOf(stack, table));
    if(order == before)
    {
        store.remember(layerIndex, before);    // the numbers changed, the stacking did not
        return false;
    }

    // Look up all the cells before touching the list
    QMap<int, Cell*> byId;
    foreach(Cell * c, stack)
        byId[c->id()] = c;
    QList<Cell*> sorted;
    for(std::size_t i = 0; i < order.size(); ++i)
    {
        Cell * c = byId.value(order[i], 0);
        if(!c)
            return false;
        sorted << c;
    }
    if(sorted.size() != stack.size())
        return false;

    ZOrderedCells & z = zOrderingOf(vac);
    z.clear();
    foreach(Cell * c, sorted)
        z.insertLast(c);

    store.remember(layerIndex, order);
    finish(vac, false);
    return true;
}

// ---------------------------- Cutting faces for holes ----------------------------

// The result of cutting an inbetween face by a keyframe
struct Cut
{
    KeyFace * key;            // 0 if nothing has been done
    InbetweenFace * before;   // the faces on both sides of the key face (0 if they could not be found)
    InbetweenFace * after;
    Cut() : key(0), before(0), after(0) {}
};

// The face of `cells` which lives from `from` to `to` (the first one by id, if there are several)
InbetweenFace * faceLivingBetween(const CellSet & cells, const Time & from, const Time & to)
{
    InbetweenFace * best = 0;
    foreach(Cell * c, cells)
    {
        InbetweenFace * f = c->toInbetweenFace();
        if(f && f->beforeTime() == from && f->afterTime() == to && (!best || f->id() < best->id()))
            best = f;
    }
    return best;
}

// Cuts the face by a keyframe at `time`, which must be strictly inside its life. The face does not
// exist anymore afterwards: it is replaced by `before`, `key` and `after`.
Cut cutInbetweenFace(VAC * vac, InbetweenFace * face, const Time & time)
{
    const Time from = face->beforeTime();
    const Time to = face->afterTime();

    Cut cut;
    cut.key = cutFace(vac, face, time);
    if(cut.key)
    {
        cut.before = faceLivingBetween(cut.key->temporalStarBefore(), from, time);
        cut.after = faceLivingBetween(cut.key->temporalStarAfter(), time, to);
    }
    return cut;
}

Outcome applyHoles(VAC * vac, InbetweenFace * outer, const HoleSet & set, int layerIndex)
{
    const bool cutFirst = outer->beforeTime() < set.first;
    const bool cutLast = set.last < outer->afterTime();

    // No cut: the hole lives as long as the face (the key faces at its ends are left alone)
    if(!cutFirst && !cutLast)
    {
        foreach(const AnimatedCycle & hole, set.cycles)
            outer->addAnimatedCycle(hole);
        return Done;
    }

    // The face is going to be replaced by its pieces, which take over its selection and its depth
    const bool wasSelected = outer->isSelected();
    const int outerId = outer->id();
    bool hasDepth = false;
    double depth = 0;
    if(layerIndex >= 0)
    {
        const QList<Cell*> stack = stackingOf(vac);
        DepthMap & table = depthsOfLayer(layerIndex, stack);
        depthStore().remember(layerIndex, idsOf(stack));    // undo brings back these numbers
        DepthMap::const_iterator it = table.find(outerId);
        if(it != table.end())
        {
            hasDepth = true;
            depth = it->second;
        }
    }

    // Cut where the hole starts, then where it stops. `holePiece` is the face which will have the
    // hole: the one living from `first` to `last`.
    InbetweenFace * holePiece = outer;
    QList<InbetweenFace*> pieces;    // all the faces which replace `outer`
    QList<KeyFace*> keys;            // the key faces created by the cuts
    KeyFace * keyAtFirst = 0;
    KeyFace * keyAtLast = 0;
    bool changed = false;
    bool ok = true;

    if(cutFirst)
    {
        const Cut cut = cutInbetweenFace(vac, holePiece, set.first);
        changed = (cut.key != 0);
        if(!cut.key || !cut.before || !cut.after)
        {
            ok = false;
        }
        else
        {
            keyAtFirst = cut.key;
            keys << cut.key;
            pieces << cut.before;
            holePiece = cut.after;
        }
    }
    if(ok && cutLast)
    {
        const Cut cut = cutInbetweenFace(vac, holePiece, set.last);
        changed = changed || (cut.key != 0);
        if(!cut.key || !cut.before || !cut.after)
        {
            ok = false;
        }
        else
        {
            keyAtLast = cut.key;
            keys << cut.key;
            holePiece = cut.before;
            pieces << cut.after;
        }
    }
    if(!ok)
    {
        showMessage(QObject::tr("Internal error: the inbetween face could not be cut by keyframes, "
                                "the hole has not been added."));
        // if something has been cut, the caller must make the checkpoint for undo
        return changed ? Done : Failed;
    }
    pieces << holePiece;

    // The holes, and their key cycles at the keyframes created
    foreach(const AnimatedCycle & hole, set.cycles)
        holePiece->addAnimatedCycle(hole);
    if(keyAtFirst)
    {
        foreach(const Cycle & c, set.firsts)
        {
            if(c.isValid())
                keyAtFirst->addCycle(c);
        }
    }
    if(keyAtLast)
    {
        foreach(const Cycle & c, set.lasts)
        {
            if(c.isValid())
                keyAtLast->addCycle(c);
        }
    }

    // The face was selected, not the key faces which VPaint selects after a cut
    if(wasSelected)
    {
        foreach(KeyFace * k, keys)
            vac->removeFromSelection(k, false);
        foreach(InbetweenFace * p, pieces)
            vac->addToSelection(p, false);
    }

    // The pieces have the depth the face had
    if(layerIndex >= 0)
    {
        DepthMap & table = depthStore().current(layerIndex);
        table.erase(outerId);
        if(hasDepth)
        {
            foreach(InbetweenFace * p, pieces)
                table[p->id()] = depth;
            foreach(KeyFace * k, keys)
                table[k->id()] = depth;
        }
        depthStore().remember(layerIndex, idsOf(stackingOf(vac)));
    }
    return Done;
}

// Shows the depth of the selected faces in the box
void refreshDepthBox(Scene * scene, QLineEdit * edit)
{
    Layer * layer = scene ? scene->activeLayer() : 0;
    VAC * vac = layer ? layer->vac() : 0;
    QList<Cell*> faces;
    const DepthMap * table = 0;
    if(vac)
    {
        // (done even if no face is selected, so that the numbers follow undo and redo)
        table = &depthsOfLayer(scene->activeLayerIndex(), stackingOf(vac));
        faces = selectedFaces(vac);
    }

    if(faces.isEmpty() || !table)
    {
        edit->setText(QString());
        edit->setPlaceholderText(QObject::tr("no face"));
        edit->setEnabled(false);
        return;
    }

    std::vector<double> values;
    foreach(Cell * f, faces)
        values.push_back(depthOf(f, *table));

    edit->setEnabled(true);
    double common = 0;
    if(commonDepth(values, common))
    {
        edit->setText(QString::fromStdString(formatDepth(common)));
        edit->setPlaceholderText(QString());
    }
    else
    {
        edit->setText(QString());
        edit->setPlaceholderText(QObject::tr("mixed"));
    }
}

// The user has typed a number (Enter, or the box loses the focus)
void commitDepthBox(Scene * scene, QLineEdit * edit)
{
    static bool busy = false;
    if(busy)
        return;
    busy = true;

    if(edit->isModified())
    {
        Layer * layer = scene->activeLayer();
        VAC * vac = layer ? layer->vac() : 0;
        double depth = 0;
        if(vac && parseDepth(edit->text().toStdString(), depth))
            setDepthOfSelection(vac, scene->activeLayerIndex(), depth);
        refreshDepthBox(scene, edit);     // also puts back the number if what was typed is not one
    }
    if(edit->hasFocus())
        edit->clearFocus();               // so that the shortcuts (I, H, ...) work again
    busy = false;
}

// Adds the box to the top tool bar (the one of the tool options). Returns false if it
// does not exist yet.
bool installDepthBox(Scene * scene)
{
    if(scene->property("inbetweenFaceExtDepthBox").toBool())
        return true;

    Global * g = global();
    QToolBar * bar = g ? g->toolModeToolBar() : 0;
    if(!bar)
        return false;

    QLabel * label = new QLabel(QObject::tr("  Depth: "), bar);
    QLineEdit * edit = new QLineEdit(bar);
    edit->setFixedWidth(90);
    edit->setValidator(new QRegularExpressionValidator(
        QRegularExpression("[+-]?[0-9]{0,9}([.,][0-9]{0,6})?"), edit));
    const QString tip = QObject::tr(
        "Depth of the selected faces (key faces and inbetween faces): the larger "
        "the number, the closer to the front. Positive or negative numbers, "
        "e.g. 2, -1, 0.5. Press Enter to apply.");
    label->setToolTip(tip);
    edit->setToolTip(tip);

    bar->addSeparator();
    bar->addWidget(label);
    bar->addWidget(edit);

    QPointer<Scene> sceneGuard(scene);
    QPointer<QLineEdit> editGuard(edit);
    QObject::connect(scene, &Scene::selectionChanged, edit, [sceneGuard, editGuard]()
    {
        if(sceneGuard.data() && editGuard.data())
            refreshDepthBox(sceneGuard.data(), editGuard.data());
    });
    QObject::connect(edit, &QLineEdit::editingFinished, edit, [sceneGuard, editGuard]()
    {
        if(sceneGuard.data() && editGuard.data())
            commitDepthBox(sceneGuard.data(), editGuard.data());
    });

    refreshDepthBox(scene, edit);
    scene->setProperty("inbetweenFaceExtDepthBox", true);
    return true;
}

// ------------------------------- Paint bucket ------------------------------
//
// With the Paint tool, VPaint shows (and, on click, creates) the face under the cursor
// which it finds in VAC::updateToBePaintedFace(), called by View::MoveEvent() each time
// the mouse moves. On busy drawings it often finds nothing, and the click then paints
// the background. When this happens, and only then, the face is computed here, with
// PlanarMap, and stored where VPaint keeps it (VAC::toBePaintedFace_, private, reached
// as KeyFace::cycles_ above): VAC::paint() then creates it as if it had found it.
//
// Two moments:
//   - when the mouse rests (an event filter sees the mouse moves: it waits until VPaint
//     is done with the event, and then looks at what VPaint found), for the preview;
//   - on the release of the left button, before VPaint creates the face (the filter sees
//     the event first), in case the mouse had no time to rest.

struct VacToBePaintedTag
{
    typedef PreviewKeyFace * VAC::*type;
    friend type ifextAccess(VacToBePaintedTag);
};

template struct PrivateMember<VacToBePaintedTag, &VAC::toBePaintedFace_>;

PreviewKeyFace * & toBePaintedFaceOf(VAC * vac)
{
    return vac->*ifextAccess(VacToBePaintedTag());
}

// The points of a key edge, one after the other. KeyEdge::getSampling() builds a QList of
// EdgeSample, a type which is bigger than a pointer: every sample is allocated on the heap, about
// 2000 allocations for a long stroke, at each call. The LinearSpline which holds the points gives
// them without any allocation.
struct EdgePoints
{
    LinearSpline * spline;
    QList<EdgeSample> samples;      // only when the geometry is not a LinearSpline
    int count;

    EdgePoints(KeyEdge * edge, Time time) :
        spline(dynamic_cast<LinearSpline*>(edge->geometry())),
        count(0)
    {
        if(spline)
        {
            count = spline->size();
        }
        else
        {
            samples = edge->getSampling(time);
            count = samples.size();
        }
    }

    Pt at(int i) const
    {
        const EdgeSample s = spline ? (*spline)[i] : samples[i];
        return Pt(s.x(), s.y());
    }
};

inline void hashMix(quint64 & h, quint64 v)
{
    h = (h ^ v) * 1099511628211ULL;
}

inline quint64 hashBits(double d)
{
    quint64 u = 0;
    std::memcpy(&u, &d, sizeof(u));
    return u;
}

struct BucketScene
{
    std::vector<PbEdge> edges;
    std::map<int, KeyEdge*> byId;
    quint64 hash;
    BucketScene() : hash(0) {}
};

// The key edges of the frame. Returns a hash of everything the planar map depends on (the edges
// themselves, their vertices, all their points): when it is the same as before, the map is the same.
// The edges are also copied into `out` as plain data, when it is not null.
quint64 scanBucketScene(VAC * vac, Time time, BucketScene * out)
{
    quint64 h = 1469598103934665603ULL;
    const KeyEdgeList list = vac->instantEdges(time);
    foreach(KeyEdge * edge, list)
    {
        if(!edge)
            continue;
        int startId = -1, endId = -1;
        if(!edge->isClosed())
        {
            KeyVertex * a = edge->startVertex();
            KeyVertex * b = edge->endVertex();
            if(!a || !b)
                continue;
            startId = a->id();
            endId = b->id();
        }
        const EdgePoints points(edge, time);
        hashMix(h, static_cast<quint64>(reinterpret_cast<quintptr>(edge)));
        hashMix(h, static_cast<quint64>(static_cast<qint64>(edge->id())));
        hashMix(h, static_cast<quint64>(static_cast<qint64>(startId)));
        hashMix(h, static_cast<quint64>(static_cast<qint64>(endId)));
        hashMix(h, static_cast<quint64>(points.count));
        PbEdge pe;
        if(out)
        {
            pe.id = edge->id();
            pe.start = startId;
            pe.end = endId;
            pe.pts.reserve(static_cast<std::size_t>(points.count));
        }
        for(int i = 0; i < points.count; ++i)
        {
            const Pt p = points.at(i);
            hashMix(h, hashBits(p.x));
            hashMix(h, hashBits(p.y));
            if(out)
                pe.pts.push_back(p);
        }
        if(out)
        {
            out->edges.push_back(pe);
            out->byId[pe.id] = edge;
        }
    }
    if(out)
        out->hash = h;
    return h;
}

bool cycleFromWalk(const std::vector<Half> & walk, const std::map<int, KeyEdge*> & byId, Cycle & out)
{
    if(walk.empty())
        return false;
    QList<KeyHalfedge> halfedges;
    for(std::size_t i = 0; i < walk.size(); ++i)
    {
        const std::map<int, KeyEdge*>::const_iterator it = byId.find(walk[i].edge);
        if(it == byId.end() || !it->second)
            return false;
        halfedges << KeyHalfedge(it->second, walk[i].side);
    }
    out = Cycle(halfedges);
    return out.isValid();
}

// What is worth keeping between two mouse moves: the planar map of the frame (as long as the
// drawing does not change) and the face under the cursor, already triangulated (as long as the
// cursor stays in it). Building the map takes a fraction of a millisecond, but reading the strokes
// and triangulating a large face take much more, and the mouse moves all the time.
struct BucketCache
{
    QPointer<VAC> vac;
    Time time;
    quint64 hash;
    bool valid;
    BucketScene scene;
    std::shared_ptr<PlanarMap> map;
    std::vector<int> faceKey;       // the face of `preview`: halfedges of the outer boundary, then of the holes
    PreviewKeyFace * preview;       // owned

    BucketCache() : hash(0), valid(false), preview(0) {}
    ~BucketCache() { delete preview; }

    void reset()
    {
        valid = false;
        hash = 0;
        scene = BucketScene();
        map.reset();
        faceKey.clear();
        delete preview;
        preview = 0;
    }

private:
    BucketCache(const BucketCache &);
    BucketCache & operator=(const BucketCache &);
};

// Brings the cache up to date with the drawing. Returns whether there are edges to look at.
bool refreshBucketCache(BucketCache & cache, VAC * vac, Time time)
{
    const quint64 hash = scanBucketScene(vac, time, 0);
    if(cache.valid && cache.vac.data() == vac && cache.time == time && cache.hash == hash)
        return !cache.scene.edges.empty();
    cache.reset();
    cache.vac = vac;
    cache.time = time;
    cache.hash = scanBucketScene(vac, time, &cache.scene);
    cache.valid = true;
    if(cache.scene.edges.empty())
        return false;
    cache.map.reset(new PlanarMap(cache.scene.edges));
    return true;
}

std::vector<int> keyOfFace(const PbFace & face)
{
    std::vector<int> key;
    for(std::size_t i = 0; i < face.outer.size(); ++i)
        key.push_back(2 * face.outer[i].edge + (face.outer[i].side ? 1 : 0));
    for(std::size_t h = 0; h < face.holes.size(); ++h)
    {
        key.push_back(-1);
        for(std::size_t i = 0; i < face.holes[h].size(); ++i)
            key.push_back(2 * face.holes[h][i].edge + (face.holes[h][i].side ? 1 : 0));
    }
    return key;
}

// The cycles of a face of the planar map: the outer boundary, then the holes.
bool cyclesOfFace(const PbFace & face, const std::map<int, KeyEdge*> & byId, QList<Cycle> & cycles)
{
    Cycle outer;
    if(!cycleFromWalk(face.outer, byId, outer))
        return false;
    QList<Cycle> res;
    res << outer;
    for(std::size_t i = 0; i < face.holes.size(); ++i)
    {
        Cycle hole;
        if(cycleFromWalk(face.holes[i], byId, hole))
            res << hole;
    }
    cycles = res;
    return true;
}

// PreviewKeyFace::operator<< triangulates everything it holds each time it is called, and the
// constructor which takes a list does not triangulate: all the cycles but the last one go
// through the constructor, so that the triangulation is done once.
void setPreviewFace(PreviewKeyFace * & slot, const QList<Cycle> & cycles)
{
    QList<Cycle> head = cycles;
    const Cycle last = head.takeLast();
    PreviewKeyFace face(head);
    face << last;
    if(!slot)
        slot = new PreviewKeyFace;
    *slot = face;
}

// If VPaint found no face under the cursor, gives it the one of the planar map. Returns
// whether the face to be painted has been set; `shown` receives the key of that face.
bool prepareBucket(View * view, BucketCache & cache, std::vector<int> * shown = 0)
{
    if(shown)
        shown->clear();
    Global * g = global();
    if(!view || !g || g->toolMode() != Global::PAINT)
        return false;
    Scene * scene = view->scene();
    VAC * vac = scene ? scene->activeVAC() : 0;
    if(!vac)
        return false;
    if(vac->hoveredCell())
        return false;     // painting recolors this cell: nothing to do with faces
    PreviewKeyFace * & slot = toBePaintedFaceOf(vac);
    if(slot && slot->numCycles() > 0)
        return false;     // VPaint found one
    if(!refreshBucketCache(cache, vac, view->activeTime()))
        return false;
    const Eigen::Vector2d cursor = g->sceneCursorPos();
    PbFace face;
    if(!cache.map->faceAt(Pt(cursor[0], cursor[1]), face))
        return false;
    const std::vector<int> key = keyOfFace(face);
    if(!cache.preview || key != cache.faceKey)
    {
        QList<Cycle> cycles;
        if(!cyclesOfFace(face, cache.scene.byId, cycles))
            return false;
        setPreviewFace(cache.preview, cycles);
        cache.faceKey = key;
    }
    if(!slot)
        slot = new PreviewKeyFace;
    *slot = *cache.preview;
    if(shown)
        *shown = key;
    return true;
}

class BucketFilter : public QObject
{
public:
    explicit BucketFilter(QObject * parent = 0) :
        QObject(parent),
        queued_(false)
    {
    }

    bool eventFilter(QObject * watched, QEvent * event) override
    {
        const QEvent::Type type = event->type();
        if(type != QEvent::MouseMove && type != QEvent::MouseButtonRelease)
            return false;
        View * view = qobject_cast<View*>(watched);
        if(!view)
            return false;
        Global * g = global();
        if(!g || g->toolMode() != Global::PAINT)
            return false;
        if(type == QEvent::MouseMove)
        {
            // VPaint handles this event after us, and then asks for a repaint, which is done after
            // the events which are already posted: ours, posted now, comes first. The face is in
            // place when the view is painted, and the view is painted once.
            view_ = view;
            if(!queued_)
            {
                queued_ = true;
                QMetaObject::invokeMethod(this, [this]() { queued_ = false; afterMove(); }, Qt::QueuedConnection);
            }
        }
        else if(static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton)
        {
            // VPaint creates the face right after this
            prepareBucket(view, cache_);
        }
        return false;   // never consume
    }

private:
    bool queued_;
    QPointer<View> view_;
    BucketCache cache_;
    std::vector<int> lastShown_;

    void afterMove()
    {
        View * view = view_.data();
        if(!view)
            return;
        std::vector<int> shown;
        prepareBucket(view, cache_, &shown);
        // another paint only if the face which is shown is not the one which VPaint is about to paint
        if(shown != lastShown_)
        {
            lastShown_ = shown;
            view->update();
        }
    }
};

void installBucketFilter()
{
    static QPointer<BucketFilter> filter;
    if(filter)
        return;
    QCoreApplication * app = QCoreApplication::instance();
    if(!app)
        return;
    filter = new BucketFilter(app);
    app->installEventFilter(filter.data());
}

// ---------------------------------- Hook -----------------------------------
//
// The actions "Inbetween selection" (I), "Add Holes" (H) and "Remove Holes" (Ctrl+H)
// of VPaint are connected to Scene::inbetweenSelection(), addCyclesToFace() and
// removeCyclesFromFace(). Once the main window exists, we replace each connection by
// ours: it first tries to handle the selection (faces, inbetween faces), and
// otherwise calls the original slot, so that everything else behaves exactly as
// before. The shortcuts, icons and buttons are those of VPaint (the actions are
// the same objects).

enum HookKind
{
    HookInbetween,
    HookAddHoles,
    HookRemoveHoles
};

Outcome runExtension(HookKind kind, VAC * vac, int layerIndex)
{
    switch(kind)
    {
    case HookInbetween:   return inbetweenSelectionExt(vac);
    case HookAddHoles:    return addHolesExt(vac, layerIndex);
    case HookRemoveHoles: return removeHolesExt(vac);
    }
    return NotHandled;
}

void runOriginal(HookKind kind, Scene * scene)
{
    switch(kind)
    {
    case HookInbetween:   scene->inbetweenSelection(); break;
    case HookAddHoles:    scene->addCyclesToFace(); break;
    case HookRemoveHoles: scene->removeCyclesFromFace(); break;
    }
}

// Returns whether the action was connected to the original slot
bool disconnectOriginal(HookKind kind, QAction * action, Scene * scene)
{
    switch(kind)
    {
    case HookInbetween:   return QObject::disconnect(action, SIGNAL(triggered()), scene, SLOT(inbetweenSelection()));
    case HookAddHoles:    return QObject::disconnect(action, SIGNAL(triggered()), scene, SLOT(addCyclesToFace()));
    case HookRemoveHoles: return QObject::disconnect(action, SIGNAL(triggered()), scene, SLOT(removeCyclesFromFace()));
    }
    return false;
}

bool hookAction(MainWindow * mainWindow, Scene * scene, HookKind kind, const QKeySequence & key)
{
    QList<QAction*> candidates = mainWindow->actions();
    candidates += mainWindow->findChildren<QAction*>();
    if(Global * g = global())
        candidates += g->findChildren<QAction*>();

    foreach(QAction * action, candidates)
    {
        if(!(action->shortcut() == key))
            continue;
        if(action->property("inbetweenFaceExtHooked").toBool())
            return true;
        if(!disconnectOriginal(kind, action, scene))
            continue;   // not the action we are looking for

        QPointer<Scene> sceneGuard(scene);
        QObject::connect(action, &QAction::triggered, action, [sceneGuard, kind]()
        {
            Scene * s = sceneGuard.data();
            if(!s)
                return;
            Layer * layer = s->activeLayer();
            VAC * vac = layer ? layer->vac() : 0;
            if(vac && runExtension(kind, vac, s->activeLayerIndex()) != NotHandled)
                return;
            runOriginal(kind, s);
        });
        action->setProperty("inbetweenFaceExtHooked", true);
        if(kind == HookInbetween)
        {
            action->setStatusTip(QObject::tr(
                "Automatically create inbetweens to interpolate the selection "
                "(vertices, edges, faces, face-vertex, face-edges)."));
        }
        return true;
    }
    return false;
}

bool installHook()
{
    foreach(QWidget * widget, QApplication::topLevelWidgets())
    {
        MainWindow * mainWindow = qobject_cast<MainWindow*>(widget);
        if(!mainWindow)
            continue;
        Scene * scene = mainWindow->scene();
        if(!scene)
            continue;

        const bool a = hookAction(mainWindow, scene, HookInbetween, QKeySequence(Qt::Key_I));
        const bool b = hookAction(mainWindow, scene, HookAddHoles, QKeySequence(Qt::Key_H));
        const bool c = hookAction(mainWindow, scene, HookRemoveHoles, QKeySequence(Qt::CTRL + Qt::Key_H));
        const bool d = installDepthBox(scene);
        return a && b && c && d;
    }
    return false;
}

// The main window is created after the QApplication: try again until it is there.
void installHookWhenReady(int attempt)
{
    if(installHook() || attempt >= 300)
        return;
    QTimer::singleShot(100, QCoreApplication::instance(), [attempt]() { installHookWhenReady(attempt + 1); });
}

void startup()
{
    QTimer::singleShot(0, QCoreApplication::instance(), []()
    {
        installBucketFilter();
        installHookWhenReady(0);
    });
}

} // end anonymous namespace

} // end namespace IFExt
} // end namespace VectorAnimationComplex

namespace
{

void inbetweenFaceExtStartup()
{
    VectorAnimationComplex::IFExt::startup();
}

} // end anonymous namespace

// Called when the QApplication is constructed, i.e., before the main window exists:
// nothing else in VPaint needs to know about this file.
Q_COREAPP_STARTUP_FUNCTION(inbetweenFaceExtStartup)
