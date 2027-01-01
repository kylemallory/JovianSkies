MeshData crescent() {
    using namespace sj::metis;
    MeshData m;
    crescentArm(m, kArcStartDeg, -90 - kArcGapDeg);
    crescentArm(m, -90 + kArcGapDeg, kArcEndDeg);
    return m;
}

static void crescentArm(MeshData& m, double th0, double th1) {
    using namespace sj::metis;
    const float h = float(kHalfThickness);
    std::vector<QVector3D> outer, inner;
    const int n = std::max(2, int(std::round((th1 - th0) / 5)));
    for (int i = 0; i <= n; ++i) {
        const double th = th0 + (th1 - th0) * i / n;
        const double a = th * sj::kDeg, ro = crescentOuter(th);
        outer.push_back(QVector3D(float(ro * std::cos(a)), 0, float(ro * std::sin(a))));
        inner.push_back(QVector3D(float(kRin * std::cos(a)), 0, float(kRin * std::sin(a))));
    }
    const QVector3D up(0, h, 0), dn(0, -h, 0);
    for (size_t i = 0; i + 1 < outer.size(); ++i) {
        const QVector3D o0 = outer[i], o1 = outer[i + 1], i0 = inner[i], i1 = inner[i + 1];
        // Bevelled top/bottom: inset the faces slightly and chamfer the outer edge.
        m.tri(o0 * 0.985f + up, o1 * 0.985f + up, i1 + up, {0, 1, 0});
        m.tri(o0 * 0.985f + up, i1 + up, i0 + up, {0, 1, 0});
        m.tri(o0 * 0.985f + dn, o1 * 0.985f + dn, i1 + dn, {0, -1, 0});
        m.tri(o0 * 0.985f + dn, i1 + dn, i0 + dn, {0, -1, 0});
        const QVector3D radial = ((o0 + o1) * 0.5f).normalized();
        const QVector3D upMid(0, h * 0.55f, 0), dnMid(0, -h * 0.55f, 0);
        m.tri(o0 * 0.985f + up, o1 * 0.985f + up, o1 + upMid, radial + QVector3D(0, 1, 0));
        m.tri(o0 * 0.985f + up, o1 + upMid, o0 + upMid, radial + QVector3D(0, 1, 0));
        m.tri(o0 + upMid, o1 + upMid, o1 + dnMid, radial);
        m.tri(o0 + upMid, o1 + dnMid, o0 + dnMid, radial);
        m.tri(o0 + dnMid, o1 + dnMid, o1 * 0.985f + dn, radial - QVector3D(0, 1, 0));
        m.tri(o0 + dnMid, o1 * 0.985f + dn, o0 * 0.985f + dn, radial - QVector3D(0, 1, 0));
        m.tri(i0 + up, i1 + up, i1 + dn, -radial);
        m.tri(i0 + up, i1 + dn, i0 + dn, -radial);
    }
    auto cap = [&](size_t i, QVector3D hint) {
        const QVector3D o = outer[i], in = inner[i];
        m.tri(o + up, in + up, in + dn, hint);
        m.tri(o + up, in + dn, o + dn, hint);
    };
    cap(0, (outer[0] - outer[1]).normalized());
    cap(outer.size() - 1, (outer.back() - outer[outer.size() - 2]).normalized());
}

Polyhedron soccerBall() {
    const float phi = (1 + std::sqrt(5.0f)) / 2;
    Polyhedron P;
    auto addCyclic = [](std::vector<QVector3D>& out, float a, float b, float c) {
        for (int sa : {-1, 1}) for (int sb : {-1, 1}) for (int sc : {-1, 1}) {
            if ((a == 0 && sa < 0) || (b == 0 && sb < 0) || (c == 0 && sc < 0)) continue;
            const float x = a * sa, y = b * sb, z = c * sc;
            out.push_back({x, y, z}); out.push_back({y, z, x}); out.push_back({z, x, y});
        }
    };
    std::vector<QVector3D> v;
    addCyclic(v, 0, 1, 3 * phi);
    addCyclic(v, 1, 2 + phi, 2 * phi);
    addCyclic(v, phi, 2, phi * phi * phi);
    for (int i = 0; i < int(v.size()); ++i)
        for (int j = i + 1; j < int(v.size()); ++j)
            if (std::fabs((v[i] - v[j]).length() - 2.0f) < 1e-3f) P.edges.push_back({i, j});
    std::vector<QVector3D> c;
    addCyclic(c, 0, 1, phi);                                    // pentagons
    for (int sx : {-1, 1}) for (int sy : {-1, 1}) for (int sz : {-1, 1}) c.push_back(QVector3D(sx, sy, sz));   // hexagons
    addCyclic(c, 0, phi, 1 / phi);                              // hexagons (this order: the other way round names points that aren't faces)
    // Orient: a hexagon centre straight ahead (+Z).
    QQuaternion rot = QQuaternion::rotationTo(QVector3D(1, 1, 1).normalized(), {0, 0, 1});
    {   // Roll about Z so the forward hexagon's top edge midpoint sits straight up: the hexagon's
        // mirror plane (a mirror plane of the whole cage) is then the pod's vertical plane.
        std::vector<QVector3D> fwd;
        for (const QVector3D& p : v) { const QVector3D q = rot.rotatedVector(p.normalized()); if (q.z() > 0.9f) fwd.push_back(q); }
        QVector3D best; float bestLen = 1e9f;
        for (size_t i = 0; i < fwd.size(); ++i)
            for (size_t j = i + 1; j < fwd.size(); ++j) {
                const float len = (fwd[i] - fwd[j]).length();
                if (len < bestLen - 1e-4f) { bestLen = len; best = (fwd[i] + fwd[j]) / 2; }
            }
        const float a = std::atan2(best.y(), best.x());
        rot = QQuaternion::fromAxisAndAngle(0, 0, 1, 90.0f - a * 57.2957795f) * rot;
    }
    for (QVector3D& p : v) P.verts.push_back(rot.rotatedVector(p.normalized()));
    for (size_t k = 0; k < c.size(); ++k) {
        const QVector3D cn = rot.rotatedVector(c[k].normalized());
        const int n = k < 12 ? 5 : 6;
        std::vector<int> idx(P.verts.size());
        for (size_t i = 0; i < idx.size(); ++i) idx[i] = int(i);
        std::partial_sort(idx.begin(), idx.begin() + n, idx.end(), [&](int a, int b) {
            return QVector3D::dotProduct(P.verts[a], cn) > QVector3D::dotProduct(P.verts[b], cn); });
        idx.resize(n);
        const QVector3D ref = (P.verts[idx[0]] - cn * QVector3D::dotProduct(P.verts[idx[0]], cn)).normalized();
        const QVector3D ref2 = QVector3D::crossProduct(cn, ref);
        std::sort(idx.begin(), idx.end(), [&](int a, int b) {
            return std::atan2(QVector3D::dotProduct(P.verts[a], ref2), QVector3D::dotProduct(P.verts[a], ref)) <
                   std::atan2(QVector3D::dotProduct(P.verts[b], ref2), QVector3D::dotProduct(P.verts[b], ref)); });
        P.faces.push_back(idx);
        P.centers.push_back(cn);
    }
    return P;
}

