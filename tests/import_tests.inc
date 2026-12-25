// ---- G2-04: 3D Studio, KMZ and IFC import (included by geom_tests.cpp)
#include <QDir>
#include <QFile>
#include <zlib.h>

static void put16(QByteArray& b, int v) { b.append(char(v & 255)); b.append(char((v >> 8) & 255)); }
static void put32(QByteArray& b, quint32 v) { for (int k = 0; k < 4; ++k) b.append(char((v >> (8 * k)) & 255)); }
static void putF(QByteArray& b, float f) { quint32 v; memcpy(&v, &f, 4); put32(b, v); }
static QByteArray chunk(int id, const QByteArray& body) { QByteArray c; put16(c, id); put32(c, 6 + body.size()); c += body; return c; }

static double defVolume(const Model& m, const Entities& E, int inst) {
    return geom::volume(m.defs[E.insts[inst].def].ents);
}
static const Entities& groupOf(const Model& m, const Entities& E, int inst) { return m.defs[E.insts[inst].def].ents; }

static void test3DS(const QString& dir) {
    // a 1 x 2 x 3 box in two halves of triangles, red, as 3ds Max writes it
    Vec3 v[8] = {{0, 0, 0}, {1, 0, 0}, {1, 2, 0}, {0, 2, 0}, {0, 0, 3}, {1, 0, 3}, {1, 2, 3}, {0, 2, 3}};
    int t[12][3] = {{0, 2, 1}, {0, 3, 2}, {4, 5, 6}, {4, 6, 7}, {0, 1, 5}, {0, 5, 4}, {1, 2, 6}, {1, 6, 5}, {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}};
    QByteArray verts; put16(verts, 8); for (auto& p : v) { putF(verts, p.x); putF(verts, p.y); putF(verts, p.z); }
    QByteArray fm("Red brick"); fm.append('\0'); put16(fm, 12); for (int i = 0; i < 12; ++i) put16(fm, i);
    QByteArray fcs; put16(fcs, 12); for (auto& f : t) { put16(fcs, f[0]); put16(fcs, f[1]); put16(fcs, f[2]); put16(fcs, 7); }
    fcs += chunk(0x4130, fm);
    QByteArray tri = chunk(0x4110, verts) + chunk(0x4120, fcs);
    QByteArray obj("Box01"); obj.append('\0'); obj += chunk(0x4100, tri);
    QByteArray matName("Red brick"); matName.append('\0');
    QByteArray rgb; rgb.append(char(200)); rgb.append(char(30)); rgb.append(char(20));
    QByteArray mat = chunk(0xA000, matName) + chunk(0xA020, chunk(0x0011, rgb));
    QByteArray ed = chunk(0xAFFF, mat) + chunk(0x4000, obj);
    QByteArray file = chunk(0x4D4D, chunk(0x0002, QByteArray(4, 3)) + chunk(0x3D3D, ed));
    QString p = dir + "/box.3ds";
    { QFile f(p); f.open(QIODevice::WriteOnly); f.write(file); }
    Model m;
    ImportOptions io;
    io.scale = 1000;   // metres
    QString err;
    int idx = importFile(m, m.root, p, io, &err);
    CHECK(idx >= 0);
    if (idx < 0) { std::printf("  3ds: %s\n", qPrintable(err)); return; }
    const Entities& outer = groupOf(m, m.root, idx);
    CHECK(outer.insts.size() == 1);
    CHECK(m.defs[outer.insts[0].def].name.startsWith("Box01"));
    const Entities& box = groupOf(m, outer, 0);
    CHECK(faces(box) == 6);            // coplanar triangles merged
    CHECK(geom::isSolid(box));
    NEAR(geom::volume(box), 1000.0 * 2000 * 3000, 1e3);
    int mf = -1;
    for (auto& f : box.faces) if (f.alive) mf = f.matFront;
    CHECK(mf >= 0 && m.materials[mf].name == "Red brick" && m.materials[mf].color == QColor(200, 30, 20));
    // every triangle listed three times, once the other way round: still a box of six faces,
    // no edge shared by more than two
    {
        QByteArray fc3; put16(fc3, 36);
        for (int rep = 0; rep < 3; ++rep)
            for (auto& f : t) {
                if (rep == 1) { put16(fc3, f[0]); put16(fc3, f[2]); put16(fc3, f[1]); }
                else { put16(fc3, f[0]); put16(fc3, f[1]); put16(fc3, f[2]); }
                put16(fc3, 7);
            }
        QByteArray fm3("Red brick"); fm3.append('\0'); put16(fm3, 36); for (int i = 0; i < 36; ++i) put16(fm3, i);
        fc3 += chunk(0x4130, fm3);
        QByteArray obj3("Box01"); obj3.append('\0'); obj3 += chunk(0x4100, chunk(0x4110, verts) + chunk(0x4120, fc3));
        QByteArray file3 = chunk(0x4D4D, chunk(0x0002, QByteArray(4, 3)) + chunk(0x3D3D, chunk(0xAFFF, mat) + chunk(0x4000, obj3)));
        { QFile f(dir + "/twice.3ds"); f.open(QIODevice::WriteOnly); f.write(file3); }
        Model m3;
        int i3 = importFile(m3, m3.root, dir + "/twice.3ds", io, &err);
        CHECK(i3 >= 0);
        if (i3 >= 0) {
            const Entities& b3 = groupOf(m3, groupOf(m3, m3.root, i3), 0);
            CHECK(faces(b3) == 6);
            int most = 0;
            for (auto& e : b3.edges) if (e.alive) most = std::max(most, (int)e.faces.size());
            CHECK(most == 2);
            CHECK(geom::isSolid(b3));
            CHECK(geom::validate(b3, 1).empty());
        }
    }
    // damaged files: bytes changed at random in the vertices and triangles. Whatever comes in is a
    // valid model, with no edge shared by a crowd of faces.
    {
        unsigned seed = 777;
        auto rnd = [&]() { seed = seed * 1103515245u + 12345u; return seed >> 8; };
        int start = file.indexOf(verts), bad = 0, tries = std::getenv("GABLE_3DS_FUZZ") ? std::atoi(std::getenv("GABLE_3DS_FUZZ")) : 200;
        for (int k = 0; k < tries; ++k) {
            QByteArray d = file;
            for (int n = 1 + (int)(rnd() % 6); n > 0; --n) {
                int at = start + (int)(rnd() % (unsigned)(d.size() - start));
                d[at] = char(rnd() & 0xff);
            }
            { QFile f(dir + "/dmg.3ds"); f.open(QIODevice::WriteOnly); f.write(d); }
            Model md;
            QString e2;
            int id = importFile(md, md.root, dir + "/dmg.3ds", io, &e2);
            takeImportNotes();
            if (id < 0) continue;
            std::function<bool(const Entities&)> ok = [&](const Entities& E) {
                if (!geom::validate(E, 1).empty()) { std::printf("  damaged 3ds %d: %s\n", k, geom::validate(E, 1)[0].c_str()); return false; }
                for (auto& in : E.insts) if (in.alive && in.def >= 0 && !ok(md.defs[in.def].ents)) return false;
                return true;
            };
            if (!ok(md.root)) ++bad;
        }
        CHECK(bad == 0);
    }
    // damaged and wrong files
    { QFile f(dir + "/bad.3ds"); f.open(QIODevice::WriteOnly); f.write(file.left(40)); }
    Model m2;
    importFile(m2, m2.root, dir + "/bad.3ds", io, &err);   // must not crash
    { QFile f(dir + "/no.3ds"); f.open(QIODevice::WriteOnly); f.write("hello"); }
    CHECK(importFile(m2, m2.root, dir + "/no.3ds", io, &err) < 0 && err.contains("3D Studio"));
}

static QByteArray deflateRaw(const QByteArray& in) {
    z_stream s{};
    deflateInit2(&s, 9, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
    QByteArray out(int(deflateBound(&s, in.size())), 0);
    s.next_in = (Bytef*)in.constData(); s.avail_in = in.size();
    s.next_out = (Bytef*)out.data(); s.avail_out = out.size();
    deflate(&s, Z_FINISH);
    out.resize(int(s.total_out));
    deflateEnd(&s);
    return out;
}
static QByteArray zipOf(const std::vector<std::pair<QString, QByteArray>>& files) {
    QByteArray z, cd;
    for (size_t k = 0; k < files.size(); ++k) {
        bool comp = k % 2 == 1;
        QByteArray data = comp ? deflateRaw(files[k].second) : files[k].second;
        quint32 crc = crc32(0, (const Bytef*)files[k].second.constData(), files[k].second.size());
        QByteArray name = files[k].first.toUtf8();
        quint32 off = z.size();
        put32(z, 0x04034b50); put16(z, 20); put16(z, 0); put16(z, comp ? 8 : 0); put16(z, 0); put16(z, 0); put32(z, crc);
        put32(z, data.size()); put32(z, files[k].second.size()); put16(z, name.size()); put16(z, 0); z += name; z += data;
        put32(cd, 0x02014b50); put16(cd, 20); put16(cd, 20); put16(cd, 0); put16(cd, comp ? 8 : 0); put16(cd, 0); put16(cd, 0); put32(cd, crc);
        put32(cd, data.size()); put32(cd, files[k].second.size()); put16(cd, name.size()); put16(cd, 0); put16(cd, 0); put16(cd, 0);
        put16(cd, 0); put32(cd, 0); put32(cd, off); cd += name;
    }
    quint32 cdo = z.size();
    z += cd;
    put32(z, 0x06054b50); put16(z, 0); put16(z, 0); put16(z, files.size()); put16(z, files.size()); put32(z, cd.size()); put32(z, cdo); put16(z, 0);
    return z;
}

// a stored (or, with deflate, compressed) zip written byte by byte, so a test can give it names,
// sizes and file modes no honest zip program would write
struct RawEntry { QByteArray name; QByteArray data; bool deflate = false; quint32 declaredSize = 0; quint32 unixMode = 0; };
static QByteArray rawZip(const std::vector<RawEntry>& files) {
    QByteArray z, cd;
    for (const RawEntry& e : files) {
        QByteArray data = e.deflate ? deflateRaw(e.data) : e.data;
        quint32 usize = e.declaredSize ? e.declaredSize : quint32(e.data.size());
        quint32 crc = crc32(0, (const Bytef*)e.data.constData(), e.data.size());
        quint32 off = z.size();
        put32(z, 0x04034b50); put16(z, 20); put16(z, 0); put16(z, e.deflate ? 8 : 0); put16(z, 0); put16(z, 0); put32(z, crc);
        put32(z, data.size()); put32(z, usize); put16(z, e.name.size()); put16(z, 0); z += e.name; z += data;
        put32(cd, 0x02014b50); put16(cd, e.unixMode ? (3 << 8) | 20 : 20); put16(cd, 20); put16(cd, 0); put16(cd, e.deflate ? 8 : 0);
        put16(cd, 0); put16(cd, 0); put32(cd, crc);
        put32(cd, data.size()); put32(cd, usize); put16(cd, e.name.size()); put16(cd, 0); put16(cd, 0); put16(cd, 0);
        put16(cd, 0); put32(cd, e.unixMode << 16); put32(cd, off); cd += e.name;
    }
    quint32 cdo = z.size();
    z += cd;
    put32(z, 0x06054b50); put16(z, 0); put16(z, 0); put16(z, files.size()); put16(z, files.size()); put32(z, cd.size()); put32(z, cdo); put16(z, 0);
    return z;
}

// SR-09: a zip inside a .kmz or .3mf must not write outside the folder it is unpacked into, nor
// unpack without end
static void testZipSafety(const QString& base) {
    QDir(base).mkpath("zs/outside");
    QString outside = base + "/zs/outside";
    auto fresh = [&](const QString& name) { QString d = base + "/zs/" + name; QDir(d).removeRecursively(); QDir().mkpath(d); return d; };
    auto emptyDir = [](const QString& d) { return QDir(d).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System).isEmpty(); };
    QByteArray abs = (outside + "/abs.txt").toUtf8();
    struct Bad { const char* what; std::vector<RawEntry> files; };
    std::vector<Bad> bad = {
        {"absolute", {{"ok.txt", "fine"}, {abs, "pwned"}}},
        {"dotdot", {{"ok.txt", "fine"}, {"../outside/dotdot.txt", "pwned"}}},
        {"dotdot-inner", {{"ok.txt", "fine"}, {"a/b/../../../outside/inner.txt", "pwned"}}},
        {"drive", {{"ok.txt", "fine"}, {"C:/Windows/evil.txt", "pwned"}}},
        {"drive-relative", {{"ok.txt", "fine"}, {"C:evil.txt", "pwned"}}},
        {"backslash", {{"ok.txt", "fine"}, {"..\\outside\\bs.txt", "pwned"}}},
        {"unc", {{"ok.txt", "fine"}, {"\\\\server\\share\\x.txt", "pwned"}}},
        {"absolute-dir", {{"ok.txt", "fine"}, {(outside + "/d/").toUtf8(), ""}}},
        {"symlink", {{"ok.txt", "fine"}, {"link", outside.toUtf8(), false, 0, 0120777}, {"link/through.txt", "pwned"}}},
        // three entries saying 768 MiB each: 2.25 GiB in all, each under the 1 GiB cap on one entry
        {"too-large-declared", {{"ok.txt", "fine"}, {"a.bin", QByteArray(4096, 'a'), true, 0x30000000u},
                                {"b.bin", QByteArray(4096, 'b'), true, 0x30000000u}, {"c.bin", QByteArray(4096, 'c'), true, 0x30000000u}}},
    };
    for (const Bad& t : bad) {
        QString d = fresh(QString("t-") + t.what), err;
        bool ok = unzipTo(rawZip(t.files), d, &err);
        CHECK(!ok);
        CHECK(!err.isEmpty());
        CHECK(emptyDir(d));   // refused before anything was written, ok.txt included
        if (ok || !emptyDir(d)) std::printf("  zip safety %s: ok=%d err=%s\n", t.what, ok, qPrintable(err));
    }
    // a real total over the cap: 3 x 64 KiB that deflate to almost nothing, cap 128 KiB
    {
        QString d = fresh("t-total"), err;
        QByteArray zip = rawZip({{"a.bin", QByteArray(65536, 'a'), true}, {"b.bin", QByteArray(65536, 'b'), true}, {"c.bin", QByteArray(65536, 'c'), true}});
        CHECK(zip.size() < 4096);
        CHECK(!unzipTo(zip, d, &err, 128 * 1024) && err.contains("more than"));
        CHECK(emptyDir(d));
        QString d2 = fresh("t-total-ok");
        CHECK(unzipTo(zip, d2, &err, 256 * 1024));
        CHECK(QFileInfo(d2 + "/c.bin").size() == 65536);
    }
    // nothing at all landed outside, or beside the folders the archives were unpacked into
    CHECK(emptyDir(outside));
    CHECK(!QFile::exists(base + "/zs/ok.txt") && !QFile::exists(base + "/outside") && !QFile::exists(base + "/zs/evil.txt"));
    CHECK(!QFile::exists("C:/Windows/evil.txt") && !QFile::exists("C:evil.txt"));
    // a normal archive still unpacks, folders, ".." inside a name ("v1..2") and all
    {
        QString d = fresh("t-normal"), err;
        CHECK(unzipTo(rawZip({{"doc.kml", "<kml/>"}, {"models/", ""}, {"models/cube v1..2.dae", "<COLLADA/>", true}, {"./textures/a.png", "png"}}), d, &err));
        QFile f(d + "/models/cube v1..2.dae");
        CHECK(f.open(QIODevice::ReadOnly) && f.readAll() == "<COLLADA/>");
        CHECK(QFile::exists(d + "/doc.kml") && QFile::exists(d + "/textures/a.png"));
    }
    // and through the importers: a .kmz or .3mf with an escaping entry fails with a message
    {
        QString p = base + "/zs/evil.kmz", err;
        { QFile f(p); f.open(QIODevice::WriteOnly); f.write(rawZip({{"doc.kml", "<kml><Document/></kml>"}, {"../../kmz-escaped.txt", "pwned"}, {abs, "pwned"}})); }
        Model m;
        ImportOptions io;
        CHECK(importFile(m, m.root, p, io, &err) < 0 && err.contains("outside"));
        QString p3 = base + "/zs/evil.3mf";
        { QFile f(p3); f.open(QIODevice::WriteOnly); f.write(rawZip({{"3D/3dmodel.model", "<model/>"}, {abs, "pwned"}})); }
        CHECK(importFile(m, m.root, p3, io, &err) < 0 && err.contains("outside"));
        CHECK(emptyDir(outside));
        CHECK(!QFile::exists(QDir::tempPath() + "/kmz-escaped.txt") && !QFile::exists(QDir::cleanPath(QDir::tempPath() + "/../kmz-escaped.txt")));
    }
}

static void testKMZ(const QString& dir) {
    // a 1 m cube in COLLADA, placed twice: at the reference point, and 10 m east turned 90°
    QString dae = R"(<?xml version="1.0"?><COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.1">
<asset><unit meter="1" name="meter"/><up_axis>Z_UP</up_axis></asset>
<library_geometries><geometry id="g"><mesh><source id="p"><float_array id="pa" count="24">0 0 0 1 0 0 1 1 0 0 1 0 0 0 1 1 0 1 1 1 1 0 1 1</float_array>
<technique_common><accessor source="#pa" count="8" stride="3"><param name="X" type="float"/><param name="Y" type="float"/><param name="Z" type="float"/></accessor></technique_common></source>
<vertices id="v"><input semantic="POSITION" source="#p"/></vertices>
<triangles count="12"><input semantic="VERTEX" source="#v" offset="0"/><p>0 2 1 0 3 2 4 5 6 4 6 7 0 1 5 0 5 4 1 2 6 1 6 5 2 3 7 2 7 6 3 0 4 3 4 7</p></triangles></mesh></geometry></library_geometries>
<library_visual_scenes><visual_scene id="s"><node id="n"><instance_geometry url="#g"/></node></visual_scene></library_visual_scenes>
<scene><instance_visual_scene url="#s"/></scene></COLLADA>)";
    double lon = 4.9, lat = 52.37, dlon = 10.0 / (6378137.0 * std::cos(lat * kPi / 180)) * 180 / kPi;
    QString kml = QString(R"(<?xml version="1.0" encoding="UTF-8"?><kml xmlns="http://www.opengis.net/kml/2.2"><Document>
<Placemark><name>Shed</name><Model><altitudeMode>relativeToGround</altitudeMode><Location><longitude>%1</longitude><latitude>%2</latitude><altitude>0</altitude></Location>
<Orientation><heading>0</heading><tilt>0</tilt><roll>0</roll></Orientation><Scale><x>1</x><y>1</y><z>1</z></Scale><Link><href>models/cube.dae</href></Link></Model></Placemark>
<Placemark><name>Barn</name><Model><Location><longitude>%3</longitude><latitude>%2</latitude><altitude>0</altitude></Location>
<Orientation><heading>90</heading></Orientation><Scale><x>2</x><y>2</y><z>2</z></Scale><Link><href>models/cube.dae</href></Link></Model></Placemark>
</Document></kml>)").arg(lon, 0, 'f', 8).arg(lat, 0, 'f', 8).arg(lon + dlon, 0, 'f', 8);
    QString p = dir + "/site.kmz";
    { QFile f(p); f.open(QIODevice::WriteOnly); f.write(zipOf({{"doc.kml", kml.toUtf8()}, {"models/cube.dae", dae.toUtf8()}})); }
    Model m;
    ImportOptions io;
    QString err;
    int idx = importFile(m, m.root, p, io, &err);
    CHECK(idx >= 0);
    if (idx < 0) { std::printf("  kmz: %s\n", qPrintable(err)); return; }
    const Entities& g = groupOf(m, m.root, idx);
    CHECK(g.insts.size() == 2);
    if (g.insts.size() != 2) return;
    CHECK(g.insts[0].name == "Shed" && g.insts[1].name == "Barn");
    Vec3 o = g.insts[1].xf.origin();
    NEAR(o.x, 10000, 5);           // 10 m east
    NEAR(o.y, 0, 5);
    Vec3 x = g.insts[1].xf.vector({1, 0, 0}), x0 = g.insts[0].xf.vector({1, 0, 0});
    NEAR(x.x, 0, 1e-6);            // heading 90°: turned clockwise...
    CHECK(x.y < 0);
    NEAR(x.length() / x0.length(), 2, 1e-9);   // ...and twice the size
    // the cube itself: 1 m, solid
    const Entities* cube = &groupOf(m, g, 0);
    while (cube->faces.empty() && !cube->insts.empty()) cube = &m.defs[cube->insts[0].def].ents;
    CHECK(faces(*cube) == 6 && geom::isSolid(*cube));
    NEAR(x0.length(), 1000, 1e-6);   // COLLADA's metres
    { QFile f(dir + "/empty.kmz"); f.open(QIODevice::WriteOnly); f.write(zipOf({{"doc.kml", QByteArray("<kml><Document/></kml>")}})); }
    CHECK(importFile(m, m.root, dir + "/empty.kmz", io, &err) < 0 && err.contains("no 3D models"));
}

static void testIFC(const QString& dir) {
    QString ifc = R"(ISO-10303-21;
HEADER;
FILE_DESCRIPTION(('ViewDefinition [CoordinationView]'),'2;1');
FILE_NAME('house.ifc','2026-10-28T00:00:00',(''),(''),'','','');
FILE_SCHEMA(('IFC4'));
ENDSEC;
DATA;
#1=IFCSIUNIT(*,.LENGTHUNIT.,.MILLI.,.METRE.);
#2=IFCUNITASSIGNMENT((#1));
#3=IFCPROJECT('0001',$,'House',$,$,$,$,$,#2);
#10=IFCCARTESIANPOINT((0.,0.,0.));
#11=IFCDIRECTION((0.,0.,1.));
#12=IFCDIRECTION((1.,0.,0.));
#13=IFCAXIS2PLACEMENT3D(#10,#11,#12);
#14=IFCLOCALPLACEMENT($,#13);
#20=IFCCARTESIANPOINT((1000.,500.,0.));
#21=IFCAXIS2PLACEMENT3D(#20,$,$);
#22=IFCLOCALPLACEMENT(#14,#21);
#30=IFCCARTESIANPOINT((2000.,100.));
#31=IFCAXIS2PLACEMENT2D(#30,$);
#32=IFCRECTANGLEPROFILEDEF(.AREA.,'Wall',#31,4000.,200.);
#33=IFCEXTRUDEDAREASOLID(#32,#13,#11,2700.);
#34=IFCSHAPEREPRESENTATION($,'Body','SweptSolid',(#33));
#35=IFCPRODUCTDEFINITIONSHAPE($,$,(#34));
#36=IFCWALL('0002',$,'Wall \X2\00C9\X0\ast',$,$,#22,#35,$,$);
#40=IFCCOLOURRGB($,0.8,0.1,0.1);
#41=IFCSURFACESTYLERENDERING(#40,0.,$,$,$,$,$,$,.NOTDEFINED.);
#42=IFCSURFACESTYLE('Red plaster',.BOTH.,(#41));
#43=IFCSTYLEDITEM(#33,(#42),$);
#50=IFCCARTESIANPOINT((0.,0.,0.));
#51=IFCCARTESIANPOINT((3000.,0.,0.));
#52=IFCCARTESIANPOINT((3000.,3000.,0.));
#53=IFCCARTESIANPOINT((0.,3000.,0.));
#54=IFCCARTESIANPOINT((0.,0.,-200.));
#55=IFCCARTESIANPOINT((3000.,0.,-200.));
#56=IFCCARTESIANPOINT((3000.,3000.,-200.));
#57=IFCCARTESIANPOINT((0.,3000.,-200.));
#60=IFCPOLYLOOP((#50,#51,#52,#53));
#61=IFCPOLYLOOP((#57,#56,#55,#54));
#62=IFCPOLYLOOP((#50,#54,#55,#51));
#63=IFCPOLYLOOP((#51,#55,#56,#52));
#64=IFCPOLYLOOP((#52,#56,#57,#53));
#65=IFCPOLYLOOP((#53,#57,#54,#50));
#140=IFCFACEOUTERBOUND(#60,.T.);
#70=IFCFACE((#140));
#141=IFCFACEOUTERBOUND(#61,.T.);
#71=IFCFACE((#141));
#142=IFCFACEOUTERBOUND(#62,.T.);
#72=IFCFACE((#142));
#143=IFCFACEOUTERBOUND(#63,.T.);
#73=IFCFACE((#143));
#144=IFCFACEOUTERBOUND(#64,.T.);
#74=IFCFACE((#144));
#145=IFCFACEOUTERBOUND(#65,.T.);
#75=IFCFACE((#145));
#76=IFCCLOSEDSHELL((#70,#71,#72,#73,#74,#75));
#77=IFCFACETEDBREP(#76);
#78=IFCSHAPEREPRESENTATION($,'Body','Brep',(#77));
#79=IFCPRODUCTDEFINITIONSHAPE($,$,(#78));
#80=IFCSLAB('0003',$,'Floor',$,$,#14,#79,$,.FLOOR.);
#90=IFCCIRCLEPROFILEDEF(.AREA.,$,$,150.);
#91=IFCEXTRUDEDAREASOLID(#90,#13,#11,2500.);
#92=IFCSHAPEREPRESENTATION($,'Body','SweptSolid',(#91));
#93=IFCREPRESENTATIONMAP(#13,#92);
#94=IFCCARTESIANPOINT((2500.,2500.,0.));
#95=IFCCARTESIANTRANSFORMATIONOPERATOR3D($,$,#94,1.,$);
#96=IFCMAPPEDITEM(#93,#95);
#97=IFCSHAPEREPRESENTATION($,'Body','MappedRepresentation',(#96));
#98=IFCPRODUCTDEFINITIONSHAPE($,$,(#97));
#99=IFCCOLUMN('0004',$,'Column',$,$,#14,#98,$,$);
#100=IFCRECTANGLEPROFILEDEF(.AREA.,$,$,1000.,2000.);
#101=IFCEXTRUDEDAREASOLID(#100,#13,#11,200.);
#102=IFCSHAPEREPRESENTATION($,'Body','SweptSolid',(#101));
#103=IFCPRODUCTDEFINITIONSHAPE($,$,(#102));
#104=IFCOPENINGELEMENT('0005',$,'Window hole',$,$,#22,#103,$,$);
#110=IFCCARTESIANPOINT((0.,0.));
#111=IFCCARTESIANPOINT((2000.,0.));
#112=IFCCARTESIANPOINT((2000.,2000.));
#113=IFCCARTESIANPOINT((0.,2000.));
#114=IFCPOLYLINE((#110,#111,#112,#113,#110));
#115=IFCCARTESIANPOINT((500.,500.));
#116=IFCCARTESIANPOINT((1500.,500.));
#117=IFCCARTESIANPOINT((1500.,1500.));
#118=IFCCARTESIANPOINT((500.,1500.));
#119=IFCPOLYLINE((#115,#116,#117,#118,#115));
#120=IFCARBITRARYPROFILEDEFWITHVOIDS(.AREA.,$,#114,(#119));
#121=IFCEXTRUDEDAREASOLID(#120,#13,#11,3000.);
#122=IFCSHAPEREPRESENTATION($,'Body','SweptSolid',(#121));
#123=IFCPRODUCTDEFINITIONSHAPE($,$,(#122));
#124=IFCSPACE('0006',$,'Courtyard',$,$,#14,#123,$,$,$,$);
#130=IFCCARTESIANPOINTLIST3D(((0.,0.,0.),(1000.,0.,0.),(0.,1000.,0.),(0.,0.,1000.)));
#131=IFCTRIANGULATEDFACESET(#130,$,.T.,((1,3,2),(1,2,4),(2,3,4),(3,1,4)),$);
#132=IFCSHAPEREPRESENTATION($,'Body','Tessellation',(#131));
#133=IFCPRODUCTDEFINITIONSHAPE($,$,(#132));
#134=IFCBUILDINGELEMENTPROXY('0007',$,'Tetra',$,$,#14,#133,$,$);
#150=IFCCARTESIANPOINT((3000.,600.));
#151=IFCAXIS2PLACEMENT2D(#150,$);
#152=IFCRECTANGLEPROFILEDEF(.AREA.,$,#151,1000.,400.);
#153=IFCCARTESIANPOINT((0.,0.,900.));
#154=IFCAXIS2PLACEMENT3D(#153,$,$);
#155=IFCEXTRUDEDAREASOLID(#152,#154,#11,1200.);
#156=IFCSHAPEREPRESENTATION($,'Body','SweptSolid',(#155));
#157=IFCPRODUCTDEFINITIONSHAPE($,$,(#156));
#158=IFCOPENINGELEMENT('0008',$,'Door hole',$,$,#14,#157,$,$);
#159=IFCRELVOIDSELEMENT('0009',$,$,$,#36,#158);
ENDSEC;
END-ISO-10303-21;
)";
    QString p = dir + "/house.ifc";
    { QFile f(p); f.open(QIODevice::WriteOnly); f.write(ifc.toUtf8()); }
    Model m;
    ImportOptions io;
    QString err;
    int idx = importFile(m, m.root, p, io, &err);
    CHECK(idx >= 0);
    if (idx < 0) { std::printf("  ifc: %s\n", qPrintable(err)); return; }
    QStringList notes = takeImportNotes();
    CHECK(notes.size() == 2 && notes[0].startsWith("1 openings for doors") && notes[1].startsWith("1 openings could not"));
    const Entities& g = groupOf(m, m.root, idx);
    std::map<QString, int> byName;
    for (int k = 0; k < (int)g.insts.size(); ++k) byName[g.insts[k].name] = k;
    CHECK(g.insts.size() == 5);          // wall, slab, column, space, proxy: the opening is not a part
    CHECK(byName.count(QString::fromUtf8("Wall Éast")));
    if (!byName.count(QString::fromUtf8("Wall Éast")) || !byName.count("Floor") || !byName.count("Column")) return;
    int w = byName[QString::fromUtf8("Wall Éast")];
    NEAR(defVolume(m, g, w), 4000.0 * 200 * 2700 - 1000.0 * 200 * 1200, 1e3);   // the door hole is cut out (G3-01)
    CHECK(geom::isSolid(groupOf(m, g, w)));
    CHECK(m.defs[g.insts[w].def].description == "IfcWall");
    BBox wb = groupOf(m, g, w).bbox();
    NEAR(wb.lo.x, 1000, 1e-3);           // placement (1000, 500) plus the profile's centre (2000, 100) less half its size
    NEAR(wb.lo.y, 500, 1e-3);
    NEAR(wb.hi.z, 2700, 1e-3);
    CHECK(m.tags[g.insts[w].tag].name == "IfcWall");
    int mf = -1;
    for (auto& f : groupOf(m, g, w).faces) if (f.alive) mf = f.matFront;
    CHECK(mf >= 0 && m.materials[mf].name == "Red plaster");
    int s = byName["Floor"];
    CHECK(geom::isSolid(groupOf(m, g, s)));
    NEAR(defVolume(m, g, s), 3000.0 * 3000 * 200, 1e3);
    int c = byName["Column"];
    BBox cb = groupOf(m, g, c).bbox();
    NEAR((cb.lo.x + cb.hi.x) / 2, 2500, 1);
    NEAR(cb.hi.z, 2500, 1e-3);
    int sp = byName["Courtyard"];
    CHECK(!m.tags[g.insts[sp].tag].visible);   // spaces start hidden
    NEAR(defVolume(m, g, sp), (4e6 - 1e6) * 3000, 1e4);  // the void is kept as a hole
    int t = byName["Tetra"];
    NEAR(defVolume(m, g, t), 1e9 / 6, 1e3);
    { QFile f(dir + "/bad.ifc"); f.open(QIODevice::WriteOnly); f.write("ISO-10303-21;\nDATA;\n#1=IFCWALL('x',$,$,$,$,#99,#98,$);\nENDSEC;"); }
    CHECK(importFile(m, m.root, dir + "/bad.ifc", io, &err) < 0 && err.contains("No building parts"));
    { QFile f(dir + "/cut.ifc"); f.open(QIODevice::WriteOnly); f.write(ifc.toUtf8().left(ifc.size() / 2)); }
    importFile(m, m.root, dir + "/cut.ifc", io, &err);   // a file cut short must not crash
}

// G3-02: 3D Studio, Google Earth and IFC 2x3 out, and back in again
static void testExports2(const QString& dir) {
    Model m;
    int red = m.addMaterial("Red brick", QColor(200, 40, 30));
    Tag wt;
    wt.name = "IfcWall";
    m.tags.push_back(wt);
    int wallTag = (int)m.tags.size() - 1;
    int wd = m.addDef("Wall", true);
    box(m.defs[wd].ents, 0, 0, 4000, 200, 2700);
    for (auto& F : m.defs[wd].ents.faces) F.matFront = red;
    Instance wi;
    wi.def = wd;
    wi.name = QString::fromUtf8("Wall Ö");
    wi.tag = wallTag;
    m.root.insts.push_back(wi);
    int cd = m.addDef("Chair", false);
    box(m.defs[cd].ents, 0, 0, 500, 500, 900);
    Instance ci;
    ci.def = cd;
    ci.xf = Mat4::translation({1000, 1000, 0});
    m.root.insts.push_back(ci);
    QString err;
    ExportOptions eo;
    // 3DS: one mesh per part, the materials named, back in with the same volumes
    CHECK(exportFile(m, dir + "/out.3ds", eo, &err));
    Model a;
    ImportOptions io;
    int ia = importFile(a, a.root, dir + "/out.3ds", io, &err);
    CHECK(ia >= 0);
    if (ia >= 0) {
        const Entities& g = groupOf(a, a.root, ia);
        CHECK(g.insts.size() == 2);
        double vol = 0;
        for (int k = 0; k < (int)g.insts.size(); ++k) vol += defVolume(a, g, k);
        NEAR(vol, 4000.0 * 200 * 2700 + 500.0 * 500 * 900, 1e3);
        CHECK(a.findMaterial("Red brick") >= 0);
    }
    // KMZ: a KML placemark at the model's location with the COLLADA model inside
    m.shadow.latitude = 52.37;
    m.shadow.longitude = 4.89;
    CHECK(exportFile(m, dir + "/out.kmz", eo, &err));
    QFile kz(dir + "/out.kmz");
    CHECK(kz.open(QIODevice::ReadOnly) && kz.readAll().contains("models/model.dae"));
    Model b;
    int ib = importFile(b, b.root, dir + "/out.kmz", io, &err);
    CHECK(ib >= 0);
    if (ib >= 0) {
        std::vector<WorldTri> tris;
        collectWorld(b, tris, nullptr, true);
        BBox bb;
        for (auto& t : tris) for (auto& p : t.p) bb.add(p);
        NEAR(bb.hi.x - bb.lo.x, 4000, 1);
        NEAR(bb.hi.z - bb.lo.z, 2700, 1);
    }
    // IFC 2x3: the wall as an IfcWall, the chair as a proxy, both solid with their names
    CHECK(exportFile(m, dir + "/out.ifc", eo, &err));
    QFile fi(dir + "/out.ifc");
    CHECK(fi.open(QIODevice::ReadOnly));
    QByteArray ifc = fi.readAll();
    CHECK(ifc.contains("FILE_SCHEMA(('IFC2X3'))") && ifc.contains("IFCWALL(") && ifc.contains("IFCBUILDINGELEMENTPROXY("));
    CHECK(ifc.contains("IFCFACETEDBREP(") && ifc.contains("IFCRELCONTAINEDINSPATIALSTRUCTURE(") && ifc.contains("IFCOWNERHISTORY("));
    CHECK(ifc.contains("'Wall \\X2\\00D6\\X0\\'"));
    Model c;
    int ic = importFile(c, c.root, dir + "/out.ifc", io, &err);
    CHECK(ic >= 0);
    if (ic >= 0) {
        const Entities& g = groupOf(c, c.root, ic);
        CHECK(g.insts.size() == 2);
        std::map<QString, int> byName;
        for (int k = 0; k < (int)g.insts.size(); ++k) byName[g.insts[k].name] = k;
        CHECK(byName.count(QString::fromUtf8("Wall Ö")) && byName.count("Chair"));
        if (byName.count(QString::fromUtf8("Wall Ö"))) {
            int w = byName[QString::fromUtf8("Wall Ö")];
            CHECK(c.tags[g.insts[w].tag].name == "IfcWall");
            CHECK(geom::isSolid(groupOf(c, g, w)));
            NEAR(defVolume(c, g, w), 4000.0 * 200 * 2700, 1e3);
            int mf = -1;
            for (auto& F : groupOf(c, g, w).faces) if (F.alive) mf = F.matFront;
            CHECK(mf >= 0 && c.materials[mf].name == "Red brick");
        }
        if (byName.count("Chair")) CHECK(c.tags[g.insts[byName["Chair"]].tag].name == "IfcBuildingElementProxy");
    }
    // G3-03: glTF (both kinds) and 3MF back in, at the right size and the right way up
    for (QString ext : {"glb", "gltf", "3mf"}) {
        CHECK(exportFile(m, dir + "/rt." + ext, eo, &err));
        Model r;
        int ir = importFile(r, r.root, dir + "/rt." + ext, io, &err);
        CHECK(ir >= 0);
        if (ir < 0) { std::printf("  %s: %s\n", qPrintable(ext), qPrintable(err)); continue; }
        std::vector<WorldTri> tris;
        collectWorld(r, tris, nullptr, true);
        BBox bb;
        double vol = 0;
        for (auto& t : tris) {
            for (auto& p : t.p) bb.add(p);
            vol += t.p[0].dot((t.p[1] - t.p[0]).cross(t.p[2] - t.p[0])) / 6;
        }
        NEAR(bb.hi.x - bb.lo.x, 4000, 1);
        NEAR(bb.hi.y - bb.lo.y, 1500, 1);
        NEAR(bb.hi.z - bb.lo.z, 2700, 1);
        NEAR(vol, 4000.0 * 200 * 2700 + 500.0 * 500 * 900, 1e4);
        bool redIn = false;
        for (auto& t : tris) redIn |= t.material >= 0 && r.materials[t.material].color.red() > 150 && r.materials[t.material].color.green() < 80;
        CHECK(redIn);
    }
    {
        QFile bad(dir + "/bad.glb");
        bad.open(QIODevice::WriteOnly);
        bad.write("glTF\x02\0\0\0\x14\0\0\0junk");
    }
    Model rb;
    CHECK(importFile(rb, rb.root, dir + "/bad.glb", io, &err) < 0 && !err.isEmpty());
    { QFile bad(dir + "/bad.3mf"); bad.open(QIODevice::WriteOnly); bad.write("PK\x03\x04 not really"); }
    CHECK(importFile(rb, rb.root, dir + "/bad.3mf", io, &err) < 0 && !err.isEmpty());
    Model e;
    CHECK(!exportFile(e, dir + "/e.ifc", eo, &err) && !err.isEmpty());
    CHECK(!exportFile(e, dir + "/e.3ds", eo, &err) && !err.isEmpty());
    CHECK(!exportFile(e, dir + "/e.kmz", eo, &err) && !err.isEmpty());
}

// SR-75: textures, buffers and material libraries a model names are read from its own folder only
static void testReferencedFiles(const QString& base) {
    QString dir = base + "/refs", mdir = dir + "/model";
    QDir().mkpath(mdir + "/sub");
    auto png = [](const QString& p, Qt::GlobalColor c) { QImage i(2, 2, QImage::Format_RGB32); i.fill(c); i.save(p, "PNG"); };
    png(dir + "/secret.png", Qt::red);       // beside the model's folder, not in it
    png(mdir + "/tex.png", Qt::green);
    png(mdir + "/sub/inner.png", Qt::blue);
    QFile::link(dir + "/secret.png", mdir + "/link.png");
    QString secretAbs = QFileInfo(dir + "/secret.png").absoluteFilePath();

    // the helper itself
    CHECK(referencedFile(mdir, mdir, "tex.png") == QFileInfo(mdir + "/tex.png").canonicalFilePath());
    CHECK(!referencedFile(mdir, mdir, "sub/../tex.png").isEmpty());
    CHECK(!referencedFile(mdir, mdir, "sub\\inner.png").isEmpty());
    CHECK(!referencedFile(mdir, mdir + "/sub", "../tex.png").isEmpty());   // up, but still inside
    CHECK(referencedFile(mdir, mdir, "../secret.png").isEmpty());
    CHECK(referencedFile(mdir, mdir, "sub/../../secret.png").isEmpty());
    CHECK(referencedFile(mdir, mdir, "..\\secret.png").isEmpty());
    CHECK(referencedFile(mdir, mdir, secretAbs).isEmpty());
    CHECK(referencedFile(mdir, mdir, "file://" + secretAbs).isEmpty());
    CHECK(referencedFile(mdir, mdir, "C:/secret.png").isEmpty());
    CHECK(referencedFile(mdir, mdir, "link.png").isEmpty());               // a link out of the folder
    CHECK(referencedFile(mdir, mdir, "missing.png").isEmpty());
    CHECK(referencedFile(mdir, mdir, "").isEmpty());

    auto textured = [](const Model& m, const QString& name) {
        for (auto& mt : m.materials) if (mt.name == name) return mt.hasTexture;
        return false;
    };
    ImportOptions io;
    QString err;
    // OBJ + MTL
    {
        QFile f(mdir + "/a.mtl"); f.open(QIODevice::WriteOnly);
        f.write(QString("newmtl Good\nKd 1 1 1\nmap_Kd tex.png\nnewmtl Up\nmap_Kd ../secret.png\nnewmtl Abs\nmap_Kd %1\n"
                        "newmtl Link\nmap_Kd link.png\n").arg(secretAbs).toUtf8());
    }
    {
        QFile f(mdir + "/a.obj"); f.open(QIODevice::WriteOnly);
        f.write("mtllib a.mtl\nv 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nv 0 0 1\nv 1 0 1\nv 1 1 1\nv 0 1 1\n"
                "usemtl Good\nf 1 2 3\nusemtl Up\nf 5 6 7\nusemtl Abs\nf 1 2 6\nusemtl Link\nf 3 4 8\n");
    }
    Model mo;
    CHECK(importFile(mo, mo.root, mdir + "/a.obj", io, &err) >= 0);
    CHECK(textured(mo, "Good"));
    CHECK(!textured(mo, "Up") && !textured(mo, "Abs") && !textured(mo, "Link"));
    {   // a material library outside the folder isn't read at all
        QFile l(dir + "/out.mtl"); l.open(QIODevice::WriteOnly); l.write("newmtl Outside\nmap_Kd model/tex.png\n");
        QFile f(mdir + "/b.obj"); f.open(QIODevice::WriteOnly);
        f.write("mtllib ../out.mtl\nv 0 0 0\nv 1 0 0\nv 1 1 0\nusemtl Outside\nf 1 2 3\n");
    }
    Model mb;
    importFile(mb, mb.root, mdir + "/b.obj", io, &err);
    CHECK(!textured(mb, "Outside"));   // its texture would have been model/tex.png

    // COLLADA
    auto dae = [](const QString& ref) {
        return QString(R"(<?xml version="1.0"?><COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.1">
<asset><unit meter="1"/><up_axis>Z_UP</up_axis></asset>
<library_images><image id="img"><init_from>%1</init_from></image></library_images>
<library_effects><effect id="fx"><profile_COMMON><technique sid="t"><lambert><diffuse><texture texture="img" texcoord="uv"/></diffuse></lambert></technique></profile_COMMON></effect></library_effects>
<library_materials><material id="mat" name="Wood"><instance_effect url="#fx"/></material></library_materials>
<library_geometries><geometry id="g"><mesh><source id="p"><float_array id="pa" count="9">0 0 0 1 0 0 1 1 0</float_array>
<technique_common><accessor source="#pa" count="3" stride="3"><param name="X" type="float"/><param name="Y" type="float"/><param name="Z" type="float"/></accessor></technique_common></source>
<vertices id="v"><input semantic="POSITION" source="#p"/></vertices>
<triangles count="1" material="m"><input semantic="VERTEX" source="#v" offset="0"/><p>0 1 2</p></triangles></mesh></geometry></library_geometries>
<library_visual_scenes><visual_scene id="s"><node id="n"><instance_geometry url="#g"><bind_material><technique_common><instance_material symbol="m" target="#mat"/></technique_common></bind_material></instance_geometry></node></visual_scene></library_visual_scenes>
<scene><instance_visual_scene url="#s"/></scene></COLLADA>)").arg(ref);
    };
    for (auto [ref, ok] : std::vector<std::pair<QString, bool>>{{"tex.png", true}, {"sub/inner.png", true}, {"../secret.png", false},
                                                                {"file://" + secretAbs, false}, {secretAbs, false}, {"link.png", false}}) {
        { QFile f(mdir + "/c.dae"); f.open(QIODevice::WriteOnly); f.write(dae(ref).toUtf8()); }
        Model mc;
        CHECK(importFile(mc, mc.root, mdir + "/c.dae", io, &err) >= 0);
        if (textured(mc, "Wood") != ok) std::printf("  dae texture %s: %s\n", qPrintable(ref), ok ? "not read" : "read");
        CHECK(textured(mc, "Wood") == ok);
    }

    // glTF: geometry from a data: URI (still fine), the picture by name; a buffer outside the folder
    QByteArray tri;
    for (float v : {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 1.f, 0.f}) putF(tri, v);
    QFile::copy(dir + "/secret.png", dir + "/secret2.png");
    { QFile f(dir + "/tri.bin"); f.open(QIODevice::WriteOnly); f.write(tri); }
    { QFile f(mdir + "/tri.bin"); f.open(QIODevice::WriteOnly); f.write(tri); }
    auto gltf = [&](const QString& buf, const QString& img) {
        QJsonObject d{{"asset", QJsonObject{{"version", "2.0"}}}, {"scene", 0},
                      {"scenes", QJsonArray{QJsonObject{{"nodes", QJsonArray{0}}}}},
                      {"nodes", QJsonArray{QJsonObject{{"mesh", 0}}}},
                      {"meshes", QJsonArray{QJsonObject{{"primitives", QJsonArray{QJsonObject{{"attributes", QJsonObject{{"POSITION", 0}}}, {"material", 0}}}}}}},
                      {"materials", QJsonArray{QJsonObject{{"name", "Paint"}, {"pbrMetallicRoughness", QJsonObject{{"baseColorTexture", QJsonObject{{"index", 0}}}}}}}},
                      {"textures", QJsonArray{QJsonObject{{"source", 0}}}},
                      {"images", QJsonArray{QJsonObject{{"uri", img}}}},
                      {"buffers", QJsonArray{QJsonObject{{"uri", buf}, {"byteLength", 36}}}},
                      {"bufferViews", QJsonArray{QJsonObject{{"buffer", 0}, {"byteLength", 36}}}},
                      {"accessors", QJsonArray{QJsonObject{{"bufferView", 0}, {"componentType", 5126}, {"count", 3}, {"type", "VEC3"}}}}};
        QFile f(mdir + "/t.gltf"); f.open(QIODevice::WriteOnly); f.write(QJsonDocument(d).toJson());
    };
    auto faceCount = [](const Model& m) {
        int n = faces(m.root);
        for (auto& df : m.defs) if (df.alive) n += faces(df.ents);
        return n;
    };
    QString dataUri = "data:application/octet-stream;base64," + QString::fromLatin1(tri.toBase64());
    struct G { QString buf, img; bool geom, tex; };
    for (const G& g : std::vector<G>{{dataUri, "tex.png", true, true}, {"tri.bin", "sub/inner.png", true, true},
                                     {dataUri, "../secret.png", true, false}, {dataUri, "%2e%2e/secret.png", true, false},
                                     {dataUri, "file://" + secretAbs, true, false}, {dataUri, "link.png", true, false},
                                     {"../tri.bin", "tex.png", false, true}, {secretAbs, "tex.png", false, true}}) {
        gltf(g.buf, g.img);
        Model mg;
        QString e2;
        importFile(mg, mg.root, mdir + "/t.gltf", io, &e2);
        bool gotGeom = faceCount(mg) > 0, gotTex = textured(mg, "Paint");
        if (gotGeom != g.geom || gotTex != g.tex)
            std::printf("  gltf %s / %s: geometry %d texture %d\n", qPrintable(g.buf.left(20)), qPrintable(g.img), gotGeom, gotTex);
        CHECK(gotGeom == g.geom);
        CHECK(gotTex == g.tex);
    }
}

// SR-63: COLLADA accessors with an offset, a stride and a skipped param; a COLLADA library node
// and a glTF node held by two parents (one definition, an instance for each); glTF positions
// interleaved in a view with an offset; a negative accessor offset refused.
static int aliveDefsNamed(const Model& m, const QString& name) {
    int n = 0;
    for (auto& d : m.defs) n += d.alive && (d.name == name || d.name.startsWith(name + "#"));   // Leg, Leg#1, ...
    return n;
}
static BBox worldBox(const Model& m, int* ntris = nullptr) {
    std::vector<WorldTri> tris;
    collectWorld(m, tris, nullptr, true);
    BBox b;
    for (auto& t : tris) for (auto& p : t.p) b.add(p);
    if (ntris) *ntris = (int)tris.size();
    return b;
}
static void testSharedAndStrided(const QString& dir) {
    ImportOptions io;
    QString err;
    // a triangle (0,0,0) (1,0,0) (1,1,0) after three numbers of padding, four numbers a point (X Y - Z)
    QString dae = R"(<?xml version="1.0"?><COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.1">
<asset><unit meter="1"/><up_axis>Z_UP</up_axis></asset>
<library_geometries><geometry id="g" name="tri"><mesh><source id="p"><float_array id="pa" count="15">9 9 9  0 0 7 0  1 0 7 0  1 1 7 0</float_array>
<technique_common><accessor source="#pa" count="3" offset="3" stride="4"><param name="X" type="float"/><param name="Y" type="float"/><param type="float"/><param name="Z" type="float"/></accessor></technique_common></source>
<vertices id="v"><input semantic="POSITION" source="#p"/></vertices>
<triangles count="1"><input semantic="VERTEX" source="#v" offset="0"/><p>0 1 2</p></triangles></mesh></geometry></library_geometries>
<library_nodes><node id="leg" name="Leg"><instance_geometry url="#g"/></node></library_nodes>
<library_visual_scenes><visual_scene id="s"><node id="table" name="Table">
<node id="a"><translate>0 0 0</translate><instance_node url="#leg"/></node>
<node id="b"><translate>5 0 0</translate><instance_node url="#leg"/></node>
</node></visual_scene></library_visual_scenes>
<scene><instance_visual_scene url="#s"/></scene></COLLADA>)";
    { QFile f(dir + "/shared.dae"); f.open(QIODevice::WriteOnly); f.write(dae.toUtf8()); }
    Model mc;
    CHECK(importFile(mc, mc.root, dir + "/shared.dae", io, &err) >= 0);
    int nt = 0;
    BBox b = worldBox(mc, &nt);
    CHECK(nt == 2);
    NEAR(b.lo.x, 0, 1e-6); NEAR(b.hi.x, 6000, 1e-6);    // the two legs, 5 m apart, 1 m wide
    NEAR(b.lo.y, 0, 1e-6); NEAR(b.hi.y, 1000, 1e-6);
    NEAR(b.lo.z, 0, 1e-6); NEAR(b.hi.z, 0, 1e-6);       // the padding (9) and the skipped param (7) not read
    CHECK(aliveDefsNamed(mc, "Leg") == 1);              // built once
    for (auto& d : mc.defs) if (d.alive && d.name == "Leg") CHECK(!d.isGroup);   // used twice: a component
    // the legs are instances of the one definition
    {
        const Entities& T = mc.defs[mc.root.insts.back().def].ents;
        CHECK(T.insts.size() == 2 && mc.defs[T.insts[0].def].ents.insts.size() == 1 &&
              mc.defs[T.insts[0].def].ents.insts[0].def == mc.defs[T.insts[1].def].ents.insts[0].def);
    }

    // glTF: positions interleaved with another VEC3 (stride 24) after 8 bytes, the shared node 3
    // held by nodes 1 and 2
    QByteArray buf(8, '\0');
    float pts[3][3] = {{0, 0, 0}, {1, 0, 0}, {1, 0, -1}};   // Y-up: -Z is +Y once Z-up
    for (auto& p : pts) { for (float v : p) putF(buf, v); for (int k = 0; k < 3; ++k) putF(buf, 9.f); }
    auto gltf = [&](qint64 accOffset) {
        QJsonObject d{{"asset", QJsonObject{{"version", "2.0"}}}, {"scene", 0},
                      {"scenes", QJsonArray{QJsonObject{{"nodes", QJsonArray{0}}}}},
                      {"nodes", QJsonArray{QJsonObject{{"name", "Pair"}, {"children", QJsonArray{1, 2}}},
                                           QJsonObject{{"children", QJsonArray{3}}},
                                           QJsonObject{{"translation", QJsonArray{5, 0, 0}}, {"children", QJsonArray{3}}},
                                           QJsonObject{{"name", "Shared"}, {"children", QJsonArray{4}}},
                                           QJsonObject{{"mesh", 0}}}},
                      {"meshes", QJsonArray{QJsonObject{{"primitives", QJsonArray{QJsonObject{{"attributes", QJsonObject{{"POSITION", 0}}}}}}}}},
                      {"buffers", QJsonArray{QJsonObject{{"uri", "data:application/octet-stream;base64," + QString::fromLatin1(buf.toBase64())}, {"byteLength", buf.size()}}}},
                      {"bufferViews", QJsonArray{QJsonObject{{"buffer", 0}, {"byteOffset", 8}, {"byteLength", buf.size() - 8}, {"byteStride", 24}}}},
                      {"accessors", QJsonArray{QJsonObject{{"bufferView", 0}, {"byteOffset", accOffset}, {"componentType", 5126}, {"count", 3}, {"type", "VEC3"}}}}};
        QFile f(dir + "/shared.gltf"); f.open(QIODevice::WriteOnly); f.write(QJsonDocument(d).toJson());
    };
    gltf(0);
    Model mg;
    CHECK(importFile(mg, mg.root, dir + "/shared.gltf", io, &err) >= 0);
    b = worldBox(mg, &nt);
    CHECK(nt == 2);
    NEAR(b.lo.x, 0, 1e-3); NEAR(b.hi.x, 6000, 1e-3);
    NEAR(b.hi.y - b.lo.y, 1000, 1e-3);
    NEAR(b.hi.z - b.lo.z, 0, 1e-3);
    CHECK(aliveDefsNamed(mg, "Shared") == 1);
    // an accessor starting before its view: refused, nothing read from outside the buffer
    gltf(-24);
    Model mn;
    CHECK(importFile(mn, mn.root, dir + "/shared.gltf", io, &err) < 0);
    std::printf("shared nodes and strided sources: ok\n");
}

// SR-63: OBJ and COLLADA keep every digit of a coordinate (they wrote 6 significant digits)
static void testExportPrecision(const QString& dir) {
    Model m;
    const double X = 1234.56789012345, Y = 987.654321098765;
    geom::addPolyline(m.root, {Vec3(0, 0, 0), Vec3(X, 0, 0), Vec3(X, Y, 0)}, true);
    CHECK(faces(m.root) == 1);
    ExportOptions eo;
    QString err;
    auto numbers = [](const QString& text) {
        std::vector<double> v;
        for (auto& t : text.split(QRegularExpression("[\\s<>\"]+"), Qt::SkipEmptyParts)) {
            bool ok = false;
            double d = t.toDouble(&ok);
            if (ok) v.push_back(d);
        }
        return v;
    };
    for (QString ext : {"obj", "dae"}) {
        CHECK(exportFile(m, dir + "/prec." + ext, eo, &err));
        QFile f(dir + "/prec." + ext);
        f.open(QIODevice::ReadOnly);
        auto v = numbers(QString::fromUtf8(f.readAll()));
        bool hasX = std::find(v.begin(), v.end(), X) != v.end(), hasY = std::find(v.begin(), v.end(), Y) != v.end();
        if (!hasX || !hasY) std::printf("  %s: coordinates written short\n", qPrintable(ext));
        CHECK(hasX && hasY);
    }
}

static void testImports() {
    QTemporaryDir d;
    testExportPrecision(d.path());
    testSharedAndStrided(d.path());
    test3DS(d.path());
    testKMZ(d.path());
    testZipSafety(d.path());
    testReferencedFiles(d.path());
    testIFC(d.path());
    testExports2(d.path());
}
