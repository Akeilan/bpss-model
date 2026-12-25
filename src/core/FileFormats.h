#pragma once
#include "core/Model.h"

namespace gable {

struct ImportOptions {
    double scale = 1.0;           // multiply incoming coordinates (to mm)
    bool mergeCoplanar = true;    // remove edges between coplanar triangles
    double smoothAngle = 20;      // soften edges with dihedral angle below this (degrees)
    bool swapYZ = false;          // Y-up source
    bool asGroup = true;
    // Files a model refers to (materials, textures, buffers) must lie inside this folder; empty:
    // the model file's own folder (SR-75).
    QString confineTo;
};

struct ExportOptions {
    double scale = 1.0;           // divide mm by this (e.g. 1000 for metres)
    bool swapYZ = false;
    bool exportEdges = false;
    bool triangulate = true;
    bool binary = true;           // STL
    bool selectionOnly = false;
};

// Exports also cover glTF 2.0 (.gltf with the data inside, or binary .glb), Y-up in metres as
// the format requires, and 3MF for printing (one object per closed shell, millimetres).

// Imports into a new group (definition) inside target; returns instance index or -1.
// Formats: 3D Modeler (.gbl), OBJ, STL, COLLADA (.dae), DXF, 3D Studio (.3ds), Google Earth (.kmz)
// and IFC (.ifc, building parts as groups on a tag per IFC class).
int importFile(Model& m, Entities& target, const QString& path, const ImportOptions& opt, QString* err);
// What the last import couldn't bring in fully, for the user (e.g. IFC openings); cleared when read.
QStringList takeImportNotes();

bool exportFile(const Model& m, const QString& path, const ExportOptions& opt, QString* err,
                const std::vector<EntRef>* sel = nullptr);

// Flattened world geometry for export & rendering helpers.
// uv: texture coordinates in tiles of the material's texture (v up), from the face's mapping
struct WorldTri { Vec3 p[3]; Vec3 n; int material; Vec2 uv[3]; int tag = 0; };   // tag: the face's, else its group's
// soft: a smoothed edge, given only when asked for, with the normals of the faces it joins (n, one
// per face) so a drawing can tell where a curved surface turns away: its outline from there
struct WorldEdge { Vec3 a, b; int tag = 0; bool soft = false; std::vector<Vec3> n; };
void collectWorld(const Model& m, std::vector<WorldTri>& tris, std::vector<WorldEdge>* edges, bool visibleOnly,
                  const std::vector<EntRef>* sel = nullptr, bool withSoft = false);

// Unpacks a zip (.kmz, .3mf) into dir, a new empty folder. Refuses the whole archive, writing
// nothing, if any entry would land outside dir (absolute, drive-letter, backslash or ".." names),
// is a symbolic link, or the entries add up to more than maxTotal bytes (SR-09).
constexpr qint64 kMaxUnzipTotal = qint64(1) << 30;   // 1 GiB, the same as the cap on one entry
bool unzipTo(const QByteArray& z, const QString& dir, QString* err, qint64 maxTotal = kMaxUnzipTotal);

// The file a model refers to by `ref` (a texture, buffer or material library), taken relative to
// the folder `base`. Empty when ref is absolute (a leading slash, a drive letter, "file://") or
// when it resolves, after ".." and symbolic links, to a place outside the folder `root`, or when
// the file isn't there. Backslashes count as folder separators (SR-75).
QString referencedFile(const QString& root, const QString& base, const QString& ref);

// Post-processing for meshes built from triangles/polygons.
void cleanupImportedMesh(Entities& E, const ImportOptions& opt);

}  // namespace gable
