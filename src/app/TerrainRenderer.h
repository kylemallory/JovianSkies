#pragma once
// Procedural terrain for the moon you're near: a cube-sphere quadtree of patches whose heights come
// from core/Terrain (the same function physics uses). Patches refine with distance, are generated on
// worker threads, cached, and drawn in the ship pass (camera-relative metres, logarithmic depth).

#include "core/World.h"

#include <QMatrix4x4>
#include <QOpenGLBuffer>
#include <QOpenGLExtraFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QVector3D>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>
#include <vector>

struct TerrainLook {               // per-body appearance
    unsigned texture = 0;          // global map (equirectangular, longitude 0 at the centre)
    bool srgb = false;
    float albedoScale = 1;
    QVector3D tint{1, 1, 1};
    float minnaert = 0.8f;
};

struct TerrainLighting {           // camera-relative metres
    QVector3D sunDir, sunE, shinePos, shineE;
    QVector3D occPos[4];
    float occR[4] = {0, 0, 0, 0};
    int occN = 0;
};

class TerrainRenderer {
public:
    TerrainRenderer();
    ~TerrainRenderer();
    void init(QOpenGLExtraFunctions* gl, const char* vsHeader, const char* fsHeader);
    // Detail: patches split when nearer than lodK x their size, down to maxLevel (~2.8e6 m / 2^level).
    void setDetail(double lodK, int maxLevel) { lodK_ = lodK; maxLevel_ = maxLevel; }
    // Draw body b's terrain for a camera at camPos (world), with viewProj for camera-relative metres.
    // Returns the number of patches drawn (0 until the first ones are ready).
    int draw(const sj::World& w, int body, const sj::Vec3& camPos, const QMatrix4x4& viewProj, float logC,
             const TerrainLook& look, const TerrainLighting& light);
    // Draw the same patches again with another projection (logC 0: ordinary depth), e.g. depth-only
    // into the ship pass so ships behind a ridge are hidden.
    int redraw(const sj::World& w, const QMatrix4x4& viewProj, float logC);
    bool covered(int body) const;  // the whole body can be drawn (its six root patches are ready)
    void clear();                  // e.g. when the seed changes
    int cached() const { return int(patches_.size()); }
    int pending() const;

private:
    struct Key {
        int body, face, level, x, y;
        bool operator<(const Key& o) const { return std::tie(body, face, level, x, y) < std::tie(o.body, o.face, o.level, o.x, o.y); }
        bool operator==(const Key& o) const { return body == o.body && face == o.face && level == o.level && x == o.x && y == o.y; }
    };
    struct KeyHash { size_t operator()(const Key& k) const; };
    struct PatchData {             // built on a worker
        Key key;
        uint32_t seed;
        sj::Vec3 center;           // body frame, m
        double radius;             // bounding radius about center, m
        std::vector<float> verts;  // pos (relative to center) 3, normal 3, body-frame direction 3
    };
    struct Patch {
        sj::Vec3 center;
        double radius = 0;
        std::unique_ptr<QOpenGLVertexArrayObject> vao;
        std::unique_ptr<QOpenGLBuffer> vbo;
        int lastUsed = 0;
    };

    static sj::Vec3 cubeDir(int face, double u, double v);   // u, v in [-1, 1]
    static PatchData build(const Key& k, uint32_t seed);
    void request(const Key& k);
    void worker();
    void uploadReady(int budget);
    void select(const sj::World& w, const Key& k, const sj::Vec3& camBody, double camDist, std::vector<Key>& out);
    bool ready(const Key& k) const { return patches_.count(k) > 0; }
    void evict();
    int drawSelected(const sj::World& w, const QMatrix4x4& viewProj, float logC);

    QOpenGLExtraFunctions* gl_ = nullptr;
    QOpenGLShaderProgram prog_;
    QOpenGLBuffer ibo_{QOpenGLBuffer::IndexBuffer};
    int indexCount_ = 0;
    std::unordered_map<Key, Patch, KeyHash> patches_;
    double lodK_ = 3.0;
    int maxLevel_ = 14;
    int frame_ = 0;
    uint32_t seed_ = 0;
    std::vector<Key> sel_;         // patches chosen this frame
    int lastBody_ = -1;
    sj::Vec3 lastCam_;
    TerrainLook lastLook_;
    TerrainLighting lastLight_;

    // Worker queue
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::deque<std::pair<Key, uint32_t>> queue_;
    std::set<Key> inFlight_;
    std::vector<PatchData> done_;
    std::vector<std::thread> threads_;
    std::atomic<bool> stop_{false};
};
