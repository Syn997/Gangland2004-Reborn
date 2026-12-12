// SPDX-License-Identifier: GPL-3.0-or-later
// formats/skin_decomposition.cpp - see skin_decomposition.h
#include "formats/skin_decomposition.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <thread>

namespace reborn {

namespace {

constexpr int kInfluences = 4;     // bones a position follows at most
constexpr int kCandidates = 10;    // bones tried for a position in the weight step
constexpr size_t kCandidateFrames = 200;   // frames they are ranked by
constexpr int kSplitRounds = 4;    // rounds of step 2 after each split
constexpr int kMinPositions = 4;   // a bone with fewer is moved to where the error is largest
constexpr double kRestPull = 0.01; // how strongly a position's rest location stays the model's (UpdateRest)

/// Rigid transform: row-major rotation and translation.
struct Rigid {
    double r[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    double t[3] = {0, 0, 0};
};

inline void Transform(const Rigid& x, const float* p, double* o) {
    o[0] = x.r[0] * p[0] + x.r[1] * p[1] + x.r[2] * p[2] + x.t[0];
    o[1] = x.r[3] * p[0] + x.r[4] * p[1] + x.r[5] * p[2] + x.t[1];
    o[2] = x.r[6] * p[0] + x.r[7] * p[1] + x.r[8] * p[2] + x.t[2];
}

/// Splits [0, count) into contiguous chunks over the hardware threads. Each index is handled exactly once and the
/// work of one index never depends on another, so the result is the same with any number of threads.
template <class Fn>
void ParallelFor(size_t count, Fn fn) {
    const size_t threads = std::min<size_t>(std::max(1u, std::thread::hardware_concurrency()), count);
    if (threads <= 1) {
        for (size_t i = 0; i < count; ++i) fn(i);
        return;
    }
    std::vector<std::thread> pool;
    const size_t chunk = (count + threads - 1) / threads;
    for (size_t t = 0; t < threads; ++t) {
        const size_t begin = t * chunk, end = std::min(count, begin + chunk);
        if (begin >= end) break;
        pool.emplace_back([=, &fn] {
            for (size_t i = begin; i < end; ++i) fn(i);
        });
    }
    for (std::thread& t : pool) t.join();
}

/// Small deterministic generator (the standard distributions differ between libraries).
struct Random {
    uint64_t state;
    explicit Random(uint32_t seed) : state(seed * 6364136223846793005ull + 1442695040888963407ull) {}
    double Next() {   // [0, 1)
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return (double)(state >> 11) * (1.0 / 9007199254740992.0);
    }
};

/// One-sided Jacobi SVD of a 3 x 3 matrix (row-major): a = u diag(s) v^T, s descending. Columns of u that the
/// matrix does not determine (rank < 3) are completed to a right-handed basis.
void Svd3(const double a[9], double u[9], double s[3], double v[9]) {
    double w[9];
    std::memcpy(w, a, sizeof(w));
    double vv[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    for (int sweep = 0; sweep < 30; ++sweep) {
        bool rotated = false;
        for (int i = 0; i < 2; ++i)
            for (int j = i + 1; j < 3; ++j) {
                double alpha = 0, beta = 0, gamma = 0;
                for (int k = 0; k < 3; ++k) {
                    alpha += w[k * 3 + i] * w[k * 3 + i];
                    beta += w[k * 3 + j] * w[k * 3 + j];
                    gamma += w[k * 3 + i] * w[k * 3 + j];
                }
                if (std::fabs(gamma) <= 1e-15 * std::sqrt(alpha * beta) || gamma == 0) continue;
                rotated = true;
                const double zeta = (beta - alpha) / (2 * gamma);
                const double t = (zeta >= 0 ? 1.0 : -1.0) / (std::fabs(zeta) + std::sqrt(1 + zeta * zeta));
                const double c = 1 / std::sqrt(1 + t * t), sn = c * t;
                for (int k = 0; k < 3; ++k) {
                    const double wi = w[k * 3 + i], wj = w[k * 3 + j];
                    w[k * 3 + i] = c * wi - sn * wj;
                    w[k * 3 + j] = sn * wi + c * wj;
                    const double vi = vv[k * 3 + i], vj = vv[k * 3 + j];
                    vv[k * 3 + i] = c * vi - sn * vj;
                    vv[k * 3 + j] = sn * vi + c * vj;
                }
            }
        if (!rotated) break;
    }
    double norm[3];
    for (int c = 0; c < 3; ++c)
        norm[c] = std::sqrt(w[c] * w[c] + w[3 + c] * w[3 + c] + w[6 + c] * w[6 + c]);
    int order[3] = {0, 1, 2};
    std::sort(order, order + 3, [&](int x, int y) { return norm[x] > norm[y]; });
    double col[3][3];
    for (int c = 0; c < 3; ++c) {
        const int src = order[c];
        s[c] = norm[src];
        for (int k = 0; k < 3; ++k) {
            v[k * 3 + c] = vv[k * 3 + src];
            col[c][k] = w[k * 3 + src];
        }
    }
    const double tiny = std::max(1e-300, s[0] * 1e-10);
    auto normalize = [](double* x) {
        const double l = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
        if (l > 0) x[0] /= l, x[1] /= l, x[2] /= l;
        return l;
    };
    auto cross = [](const double* x, const double* y, double* o) {
        o[0] = x[1] * y[2] - x[2] * y[1];
        o[1] = x[2] * y[0] - x[0] * y[2];
        o[2] = x[0] * y[1] - x[1] * y[0];
    };
    if (s[0] <= tiny) {
        col[0][0] = 1, col[0][1] = 0, col[0][2] = 0;
    } else {
        normalize(col[0]);
    }
    if (s[1] <= tiny) {   // any direction at right angles to the first
        const double axis[3] = {std::fabs(col[0][0]) < 0.9 ? 1.0 : 0.0, std::fabs(col[0][0]) < 0.9 ? 0.0 : 1.0, 0};
        cross(col[0], axis, col[1]);
        normalize(col[1]);
    } else {
        normalize(col[1]);
    }
    if (s[2] <= tiny) {
        cross(col[0], col[1], col[2]);
        normalize(col[2]);
    } else {
        normalize(col[2]);
    }
    for (int c = 0; c < 3; ++c)
        for (int k = 0; k < 3; ++k) u[k * 3 + c] = col[c][k];
}

double Det3(const double m[9]) {
    return m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
}

/// The rotation r that maximises trace(r^T m) (Kabsch): m = sum of target x source^T.
void RotationFromCovariance(const double m[9], double r[9]) {
    double u[9], s[3], v[9];
    Svd3(m, u, s, v);
    const double d = Det3(u) * Det3(v) < 0 ? -1.0 : 1.0;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            r[i * 3 + j] = u[i * 3 + 0] * v[j * 3 + 0] + u[i * 3 + 1] * v[j * 3 + 1] + d * u[i * 3 + 2] * v[j * 3 + 2];
}

/// Accumulates the weighted rigid fit of Le & Deng 4.2: minimise sum |q_i - w_i (R p_i + T)|^2.
struct RigidFit {
    double sumW2 = 0, ps[3] = {}, qs[3] = {};
    // second moments for the covariance: sum w q p^T, sum w^2 p (as ps), sum w q (as qs)
    double qp[9] = {};
    void Add(const float* p, const double* q, double w) {
        const double w2 = w * w;
        sumW2 += w2;
        for (int k = 0; k < 3; ++k) {
            ps[k] += w2 * p[k];
            qs[k] += w * q[k];
        }
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) qp[i * 3 + j] += w * q[i] * p[j];
    }
    /// False if nothing was added (the transform is left as it is).
    bool Solve(Rigid& x) const {
        if (sumW2 <= 1e-12) return false;
        double pc[3], qc[3];
        for (int k = 0; k < 3; ++k) pc[k] = ps[k] / sumW2, qc[k] = qs[k] / sumW2;
        // sum (q_i - w_i q*)(w_i (p_i - p*))^T = sum w q p^T - qs p*^T - q* ps^T + sumW2 q* p*^T
        //                                      = qp - sumW2 q* p*^T  (qs = sumW2 q*, ps = sumW2 p*)
        double m[9];
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) m[i * 3 + j] = qp[i * 3 + j] - sumW2 * qc[i] * pc[j];
        RotationFromCovariance(m, x.r);
        for (int i = 0; i < 3; ++i) x.t[i] = qc[i] - (x.r[i * 3] * pc[0] + x.r[i * 3 + 1] * pc[1] + x.r[i * 3 + 2] * pc[2]);
        return true;
    }
};

/// Solves the n x n system a x = b in place (Gaussian elimination, partial pivoting). False if singular.
bool SolveLinear(double* a, double* b, int n) {
    for (int c = 0; c < n; ++c) {
        int pivot = c;
        for (int r = c + 1; r < n; ++r)
            if (std::fabs(a[r * n + c]) > std::fabs(a[pivot * n + c])) pivot = r;
        if (std::fabs(a[pivot * n + c]) < 1e-14) return false;
        if (pivot != c) {
            for (int k = 0; k < n; ++k) std::swap(a[c * n + k], a[pivot * n + k]);
            std::swap(b[c], b[pivot]);
        }
        for (int r = c + 1; r < n; ++r) {
            const double f = a[r * n + c] / a[c * n + c];
            if (f == 0) continue;
            for (int k = c; k < n; ++k) a[r * n + k] -= f * a[c * n + k];
            b[r] -= f * b[c];
        }
    }
    for (int r = n - 1; r >= 0; --r) {
        double v = b[r];
        for (int k = r + 1; k < n; ++k) v -= a[r * n + k] * b[k];
        b[r] = v / a[r * n + r];
    }
    return true;
}

SkinPose PoseOf(const Rigid& x);   // rotation as a quaternion (below)

struct Influence {
    int bone[kInfluences] = {0, 0, 0, 0};
    double weight[kInfluences] = {1, 0, 0, 0};
    int count = 1;
};

class Decomposer {
public:
    Decomposer(const float* rest, size_t n, const std::vector<const float*>& frames, const SkinOptions& o)
        : mRest(rest), mN(n), mAll(frames), mOptions(o), mBind(rest, rest + n * 3) {
        const size_t step = (size_t)std::max(1, o.frameStep);
        for (size_t f = 0; f < frames.size(); f += step) mSample.push_back(f);
        mFixedGroup.assign(n, -1);
        for (size_t g = 0; g < o.rigidGroups.size(); ++g)
            for (uint32_t i : o.rigidGroups[g])
                if (i < n) mFixedGroup[i] = (int)g;
    }

    void Run(RecoveredSkin& out) {
        Initialise();
        Alternate(mOptions.maxRounds);
        SplitWhileNeeded();
        Alternate(mOptions.maxRounds);
        // the bones of every frame, then the same once more on all frames (weights fitted to every 4th frame alone
        // are off in the frames between)
        SolveAllFrames();
        mSample.clear();
        for (size_t f = 0; f < mAll.size(); ++f) mSample.push_back(f);
        mX = std::move(mXAll);
        Alternate(mOptions.maxRounds);
        SplitWhileNeeded();
        mXAll = std::move(mX);
        Output(out);
    }

private:
    // ------------------------------------------------------------------------------------- helpers
    const float* Rest(size_t i) const { return &mBind[i * 3]; }
    const float* Target(size_t sample, size_t i) const { return mAll[mSample[sample]] + i * 3; }
    Rigid& X(size_t sample, int bone) { return mX[sample * (size_t)mBones + (size_t)bone]; }

    /// Squared error of position i if it followed `bone` alone, over the sampled frames.
    double SingleBoneError(size_t i, int bone, size_t stride = 1) const {
        double e = 0, o[3];
        for (size_t s = 0; s < mSample.size(); s += stride) {
            Transform(mX[s * (size_t)mBones + (size_t)bone], Rest(i), o);
            const float* v = Target(s, i);
            e += (o[0] - v[0]) * (o[0] - v[0]) + (o[1] - v[1]) * (o[1] - v[1]) + (o[2] - v[2]) * (o[2] - v[2]);
        }
        return e;
    }

    /// Positions' paths through ~200 frames (and the rest pose), for k-means.
    std::vector<float> Paths(size_t& dims) const {
        const size_t stride = std::max<size_t>(1, mAll.size() / 200);
        std::vector<size_t> frames;
        for (size_t f = 0; f < mAll.size(); f += stride) frames.push_back(f);
        dims = (frames.size() + 1) * 3;
        std::vector<float> paths(mN * dims);
        for (size_t i = 0; i < mN; ++i) {
            float* p = &paths[i * dims];
            std::memcpy(p, Rest(i), 3 * sizeof(float));
            for (size_t k = 0; k < frames.size(); ++k) std::memcpy(p + 3 + k * 3, mAll[frames[k]] + i * 3, 3 * sizeof(float));
        }
        return paths;
    }

    static double PathDistance(const float* a, const float* b, size_t dims) {
        double d = 0;
        for (size_t k = 0; k < dims; ++k) d += (double)(a[k] - b[k]) * (a[k] - b[k]);
        return d;
    }

    /// Lloyd's k-means over `members` (indices into the paths); `assignment` gets 0..k-1 per member.
    void KMeans(const std::vector<float>& paths, size_t dims, const std::vector<size_t>& members, int k,
                std::vector<int>& assignment, Random& random) const {
        const size_t m = members.size();
        assignment.assign(m, 0);
        if (m == 0 || k <= 1) return;
        std::vector<double> centres((size_t)k * dims);
        // k-means++ seeding
        std::vector<double> nearest(m, std::numeric_limits<double>::max());
        size_t first = std::min(m - 1, (size_t)(random.Next() * (double)m));
        for (int c = 0; c < k; ++c) {
            const float* src = &paths[members[first] * dims];
            for (size_t d = 0; d < dims; ++d) centres[(size_t)c * dims + d] = src[d];
            double total = 0;
            for (size_t j = 0; j < m; ++j) {
                double dist = 0;
                const float* p = &paths[members[j] * dims];
                for (size_t d = 0; d < dims; ++d) dist += (p[d] - centres[(size_t)c * dims + d]) * (p[d] - centres[(size_t)c * dims + d]);
                nearest[j] = std::min(nearest[j], dist);
                total += nearest[j];
            }
            double pick = random.Next() * total;
            first = m - 1;
            for (size_t j = 0; j < m; ++j) {
                pick -= nearest[j];
                if (pick <= 0) {
                    first = j;
                    break;
                }
            }
        }
        std::vector<double> sums;
        std::vector<int> counts;
        for (int iteration = 0; iteration < 25; ++iteration) {
            bool changed = false;
            for (size_t j = 0; j < m; ++j) {
                const float* p = &paths[members[j] * dims];
                int best = 0;
                double bestDist = std::numeric_limits<double>::max();
                for (int c = 0; c < k; ++c) {
                    double dist = 0;
                    const double* centre = &centres[(size_t)c * dims];
                    for (size_t d = 0; d < dims && dist < bestDist; ++d) dist += (p[d] - centre[d]) * (p[d] - centre[d]);
                    if (dist < bestDist) bestDist = dist, best = c;
                }
                if (assignment[j] != best || iteration == 0) changed = true;
                assignment[j] = best;
            }
            if (!changed) break;
            sums.assign((size_t)k * dims, 0);
            counts.assign((size_t)k, 0);
            for (size_t j = 0; j < m; ++j) {
                const float* p = &paths[members[j] * dims];
                ++counts[(size_t)assignment[j]];
                for (size_t d = 0; d < dims; ++d) sums[(size_t)assignment[j] * dims + d] += p[d];
            }
            for (int c = 0; c < k; ++c)
                if (counts[(size_t)c] > 0)
                    for (size_t d = 0; d < dims; ++d) centres[(size_t)c * dims + d] = sums[(size_t)c * dims + d] / counts[(size_t)c];
        }
    }

    /// Rigid fit of `bone` to `members` (weight 1) in every sampled frame.
    void FitRigid(int bone, const std::vector<size_t>& members) {
        ParallelFor(mSample.size(), [&](size_t s) {
            RigidFit fit;
            double q[3];
            for (size_t i : members) {
                const float* v = Target(s, i);
                q[0] = v[0], q[1] = v[1], q[2] = v[2];
                fit.Add(Rest(i), q, 1.0);
            }
            fit.Solve(X(s, bone));
        });
    }

    void SetSingle(size_t i, int bone) {
        mW[i] = Influence();
        mW[i].bone[0] = bone;
    }

    /// The positions whose largest weight is on `bone`.
    std::vector<size_t> Dominated(int bone) const {
        std::vector<size_t> members;
        for (size_t i = 0; i < mN; ++i) {
            const Influence& w = mW[i];
            int best = 0;
            for (int k = 1; k < w.count; ++k)
                if (w.weight[k] > w.weight[best]) best = k;
            if (w.bone[best] == bone) members.push_back(i);
        }
        return members;
    }

    // ------------------------------------------------------------------------------------- step 1
    void Initialise() {
        Random random(mOptions.seed);
        // the rigid groups' own bones first, then the body's
        mGroups = (int)mOptions.rigidGroups.size();
        std::vector<size_t> free;
        for (size_t i = 0; i < mN; ++i)
            if (mFixedGroup[i] < 0) free.push_back(i);
        const int body = std::max(1, std::min(mOptions.bones, (int)free.size()));
        mBones = mGroups + body;
        mX.assign(mSample.size() * (size_t)mBones, Rigid());
        mW.assign(mN, Influence());
        mPaths = Paths(mDims);
        std::vector<int> cluster;
        KMeans(mPaths, mDims, free, body, cluster, random);
        for (size_t k = 0; k < free.size(); ++k) SetSingle(free[k], mGroups + cluster[k]);
        ForceGroups();
        for (int g = 0; g < mGroups; ++g) {
            std::vector<size_t> members;
            for (uint32_t i : mOptions.rigidGroups[(size_t)g])
                if (i < mN) members.push_back(i);
            FitRigid(g, members);
        }

        // rigid k-means: each position to the bone whose rigid motion predicts it best
        for (int iteration = 0; iteration < 6; ++iteration) {
            for (int b = mGroups; b < mBones; ++b) {
                std::vector<size_t> members = Dominated(b);
                if ((int)members.size() < kMinPositions) members = WorstRegion();
                FitRigid(b, members);
            }
            std::vector<int> best(mN, 0);
            ParallelFor(mN, [&](size_t i) {
                double bestError = std::numeric_limits<double>::max();
                for (int b = mGroups; b < mBones; ++b) {
                    const double e = SingleBoneError(i, b);
                    if (e < bestError) bestError = e, best[i] = b;
                }
            });
            for (size_t i : free) SetSingle(i, best[i]);
        }
        for (int b = mGroups; b < mBones; ++b) {
            std::vector<size_t> members = Dominated(b);
            if ((int)members.size() < kMinPositions) members = WorstRegion();
            FitRigid(b, members);
        }
        ComputeReconstruction();
    }

    /// The position with the largest error (single bone, current weights' dominant bone) and its nearest neighbours.
    std::vector<size_t> WorstRegion() {
        ComputeReconstruction();
        size_t worst = 0;
        double worstError = -1;
        for (size_t i = 0; i < mN; ++i)
            if (mPositionError[i] > worstError) worstError = mPositionError[i], worst = i;
        std::vector<std::pair<double, size_t>> byDistance;
        for (size_t i = 0; i < mN; ++i)
            byDistance.push_back({PathDistance(&mPaths[i * mDims], &mPaths[worst * mDims], mDims), i});
        const size_t count = std::min(mN, std::max<size_t>(8, mN / (size_t)std::max(1, mBones * 2)));
        std::partial_sort(byDistance.begin(), byDistance.begin() + (ptrdiff_t)count, byDistance.end());
        std::vector<size_t> members;
        for (size_t k = 0; k < count; ++k) members.push_back(byDistance[k].second);
        std::sort(members.begin(), members.end());
        return members;
    }

    // ------------------------------------------------------------------------------------- step 2
    void ComputeReconstruction() {
        mRecon.assign(mSample.size() * mN * 3, 0.0);
        mPositionError.assign(mN, 0.0);
        mPositionMax.assign(mN, 0.0);
        ParallelFor(mSample.size(), [&](size_t s) {
            double o[3];
            for (size_t i = 0; i < mN; ++i) {
                double* r = &mRecon[(s * mN + i) * 3];
                const Influence& w = mW[i];
                for (int k = 0; k < w.count; ++k) {
                    Transform(X(s, w.bone[k]), Rest(i), o);
                    for (int c = 0; c < 3; ++c) r[c] += w.weight[k] * o[c];
                }
            }
        });
        double total = 0, maxError = 0;
        for (size_t i = 0; i < mN; ++i) {
            double e = 0, worst = 0;
            for (size_t s = 0; s < mSample.size(); ++s) {
                const double* r = &mRecon[(s * mN + i) * 3];
                const float* v = Target(s, i);
                const double d = (r[0] - v[0]) * (r[0] - v[0]) + (r[1] - v[1]) * (r[1] - v[1]) + (r[2] - v[2]) * (r[2] - v[2]);
                e += d;
                worst = std::max(worst, d);
            }
            mPositionError[i] = e;
            mPositionMax[i] = worst;
            maxError = std::max(maxError, worst);
            total += e;
        }
        mRms = (float)std::sqrt(total / (double)std::max<size_t>(1, mN * mSample.size()));
        mMax = (float)std::sqrt(maxError);
    }

    /// Le & Deng 4.2: each bone in turn fitted to what the other bones leave, frame by frame.
    void UpdateBones(std::vector<Rigid>& transforms, const std::vector<const float*>& targets, std::vector<double>& recon) {
        std::vector<std::vector<std::pair<size_t, double>>> influenced((size_t)mBones);
        for (size_t i = 0; i < mN; ++i)
            for (int k = 0; k < mW[i].count; ++k)
                if (mW[i].weight[k] > 0) influenced[(size_t)mW[i].bone[k]].push_back({i, mW[i].weight[k]});
        ParallelFor(targets.size(), [&](size_t f) {
            double o[3], q[3];
            for (int b = 0; b < mBones; ++b) {
                const auto& members = influenced[(size_t)b];
                if (members.empty()) continue;
                Rigid& x = transforms[f * (size_t)mBones + (size_t)b];
                RigidFit fit;
                for (const auto& [i, w] : members) {
                    Transform(x, Rest(i), o);
                    const double* r = &recon[(f * mN + i) * 3];
                    const float* v = targets[f] + i * 3;
                    for (int c = 0; c < 3; ++c) q[c] = v[c] - (r[c] - w * o[c]);
                    fit.Add(Rest(i), q, w);
                }
                Rigid old = x;
                if (!fit.Solve(x)) continue;
                for (const auto& [i, w] : members) {
                    double before[3];
                    Transform(old, Rest(i), before);
                    Transform(x, Rest(i), o);
                    double* r = &recon[(f * mN + i) * 3];
                    for (int c = 0; c < 3; ++c) r[c] += w * (o[c] - before[c]);
                }
            }
        });
    }

    /// The bones that alone predict the position best, and those it follows now.
    std::vector<int> Candidates(size_t i) const {
        const size_t stride = std::max<size_t>(1, mSample.size() / kCandidateFrames);   // ranking needs no more
        std::vector<std::pair<double, int>> byError;
        for (int b = mGroups; b < mBones; ++b) {
            bool current = false;
            for (int k = 0; k < mW[i].count; ++k) current |= mW[i].bone[k] == b && mW[i].weight[k] > 0;
            byError.push_back({current ? -1.0 : SingleBoneError(i, b, stride), b});
        }
        const size_t count = std::min<size_t>(kCandidates, byError.size());
        std::partial_sort(byError.begin(), byError.begin() + (ptrdiff_t)count, byError.end());
        std::vector<int> result;
        for (size_t k = 0; k < count; ++k) result.push_back(byError[k].second);
        return result;
    }

    /// Per position: the best weights (non-negative, sum 1) over at most 4 of its candidate bones, by trying every
    /// subset (the exact sparse optimum among the candidates).
    void UpdateWeights() {
        std::vector<Influence> next = mW;
        ParallelFor(mN, [&](size_t i) {
            if (mFixedGroup[i] >= 0) return;
            const std::vector<int> candidates = Candidates(i);
            const int kc = (int)candidates.size();
            if (kc == 0) return;
            // gram matrix of the candidates' predictions and their products with the target
            double g[kCandidates * kCandidates] = {}, h[kCandidates] = {};
            double a[kCandidates][3];
            for (size_t s = 0; s < mSample.size(); ++s) {
                for (int c = 0; c < kc; ++c) Transform(X(s, candidates[(size_t)c]), Rest(i), a[c]);
                const float* v = Target(s, i);
                for (int c = 0; c < kc; ++c) {
                    h[c] += a[c][0] * v[0] + a[c][1] * v[1] + a[c][2] * v[2];
                    for (int d = c; d < kc; ++d) g[c * kCandidates + d] += a[c][0] * a[d][0] + a[c][1] * a[d][1] + a[c][2] * a[d][2];
                }
            }
            for (int c = 0; c < kc; ++c)
                for (int d = 0; d < c; ++d) g[c * kCandidates + d] = g[d * kCandidates + c];
            double trace = 0;
            for (int c = 0; c < kc; ++c) trace += g[c * kCandidates + c];
            const double ridge = 1e-12 * trace;

            double bestError = std::numeric_limits<double>::max();
            Influence best;
            for (int mask = 1; mask < (1 << kc); ++mask) {
                int chosen[kInfluences], n = 0;
                for (int c = 0; c < kc && n <= kInfluences; ++c)
                    if (mask & (1 << c)) {
                        if (n == kInfluences) {
                            n = kInfluences + 1;
                            break;
                        }
                        chosen[n++] = c;
                    }
                if (n > kInfluences) continue;
                // minimise w^T G w - 2 h^T w subject to sum w = 1: [2G 1; 1^T 0] [w; mu] = [2h; 1]
                const int m = n + 1;
                double kkt[(kInfluences + 1) * (kInfluences + 1)], rhs[kInfluences + 1];
                for (int r = 0; r < n; ++r) {
                    for (int c = 0; c < n; ++c)
                        kkt[r * m + c] = 2 * g[chosen[r] * kCandidates + chosen[c]] + (r == c ? 2 * ridge : 0);
                    kkt[r * m + n] = 1;
                    kkt[n * m + r] = 1;
                    rhs[r] = 2 * h[chosen[r]];
                }
                kkt[n * m + n] = 0;
                rhs[n] = 1;
                if (!SolveLinear(kkt, rhs, m)) continue;
                bool feasible = true;
                for (int r = 0; r < n; ++r)
                    if (rhs[r] < 1e-6) feasible = false;   // a zero weight is a smaller subset
                if (!feasible) continue;
                double e = 0;
                for (int r = 0; r < n; ++r) {
                    e -= 2 * h[chosen[r]] * rhs[r];
                    for (int c = 0; c < n; ++c) e += rhs[r] * rhs[c] * g[chosen[r] * kCandidates + chosen[c]];
                }
                if (e < bestError) {
                    bestError = e;
                    best = Influence();
                    best.count = n;
                    for (int r = 0; r < n; ++r) best.bone[r] = candidates[(size_t)chosen[r]], best.weight[r] = rhs[r];
                }
            }
            if (bestError < std::numeric_limits<double>::max()) next[i] = best;
        });
        mW = std::move(next);
        ForceGroups();
    }

    /// Each rigid group follows its own bone alone.
    void ForceGroups() {
        for (size_t g = 0; g < mOptions.rigidGroups.size(); ++g)
            for (uint32_t i : mOptions.rigidGroups[g])
                if (i < mN) SetSingle(i, (int)g);
    }

    /// Bones that move fewer than 4 positions go to the region with the largest error.
    void ReseedEmptyBones() {
        std::vector<int> count((size_t)mBones, 0);
        for (size_t i = 0; i < mN; ++i)
            for (int k = 0; k < mW[i].count; ++k)
                if (mW[i].weight[k] > 0) ++count[(size_t)mW[i].bone[k]];
        bool moved = false;
        for (int b = mGroups; b < mBones; ++b) {
            if (count[(size_t)b] >= kMinPositions) continue;
            const std::vector<size_t> region = WorstRegion();
            FitRigid(b, region);
            for (size_t i : region)
                if (mFixedGroup[i] < 0) SetSingle(i, b);
            moved = true;
        }
        if (moved) ComputeReconstruction();
    }

    /// What the rounds and splits minimise: the mean and the worst error, each against its target.
    double Score() const { return mRms / mOptions.targetRms + mMax / mOptions.targetMax; }

    /// Everything a round or a split changes, to go back when it made things worse.
    struct State {
        std::vector<Influence> w;
        std::vector<Rigid> x;
        std::vector<float> bind;
        int bones = 0;
    };
    State Save() const { return {mW, mX, mBind, mBones}; }
    void Restore(State&& state) {
        mW = std::move(state.w);
        mX = std::move(state.x);
        mBind = std::move(state.bind);
        mBones = state.bones;
        ComputeReconstruction();
    }

    /// Step 2. The steps are not all exact minimisations (a position's weights are chosen among candidates, a moved
    /// rest pose can mislead the next round), so a round can make things worse: the best state is kept and comes
    /// back at the end. Stops after two rounds that gain less than 1 %.
    void Alternate(int rounds) {
        ComputeReconstruction();
        std::vector<const float*> sampled;
        for (size_t f : mSample) sampled.push_back(mAll[f]);
        State best = Save();
        double bestScore = Score();
        int stalled = 0;
        for (int round = 0; round < rounds && stalled < 2; ++round) {
            UpdateWeights();
            ComputeReconstruction();
            ReseedEmptyBones();
            UpdateBones(mX, sampled, mRecon);
            UpdateRest();
            ComputeReconstruction();
            const double score = Score();
            stalled = score < bestScore * 0.99 ? 0 : stalled + 1;
            if (score < bestScore) {
                best = Save();
                bestScore = score;
            }
        }
        if (Score() > bestScore) Restore(std::move(best));
    }

    /// Step 3: more bones while the error is above the targets; the best state of all is kept.
    void SplitWhileNeeded() {
        State best = Save();
        double bestScore = Score();
        while ((mRms > mOptions.targetRms || mMax > mOptions.targetMax) && mBones < mOptions.maxBones) {
            if (!Split()) break;
            Alternate(kSplitRounds);
            if (Score() < bestScore) {
                best = Save();
                bestScore = Score();
            }
        }
        if (Score() > bestScore) Restore(std::move(best));
    }

    /// Some positions of the model's rest pose are not where the animations' rig had them (a vertex moved after
    /// the animations were made; LOANSHARK plays the bouncer's clips on a mesh of its own). Each position's rest
    /// location is solved again from its bones (a 3 x 3 least squares over the frames), pulled towards the model's
    /// by kRestPull so that well fitting positions stay where they are.
    void UpdateRest() {
        ParallelFor(mN, [&](size_t i) {
            const double pull = kRestPull * (double)mSample.size();
            const float* original = mRest + i * 3;
            double a[9] = {pull, 0, 0, 0, pull, 0, 0, 0, pull};
            double b[3] = {pull * original[0], pull * original[1], pull * original[2]};
            const Influence& w = mW[i];
            for (size_t s = 0; s < mSample.size(); ++s) {
                double m[9] = {}, t[3] = {};
                for (int k = 0; k < w.count; ++k) {
                    const Rigid& x = X(s, w.bone[k]);
                    for (int c = 0; c < 9; ++c) m[c] += w.weight[k] * x.r[c];
                    for (int c = 0; c < 3; ++c) t[c] += w.weight[k] * x.t[c];
                }
                const float* v = Target(s, i);
                for (int r = 0; r < 3; ++r) {
                    for (int c = 0; c < 3; ++c)
                        for (int k = 0; k < 3; ++k) a[r * 3 + c] += m[k * 3 + r] * m[k * 3 + c];
                    for (int k = 0; k < 3; ++k) b[r] += m[k * 3 + r] * (v[k] - t[k]);
                }
            }
            if (SolveLinear(a, b, 3))
                for (int c = 0; c < 3; ++c) mBind[i * 3 + c] = (float)b[c];
        });
    }

    // ------------------------------------------------------------------------------------- step 3
    /// One more bone (its transforms not set yet).
    int GrowBone() {
        std::vector<Rigid> grown(mSample.size() * (size_t)(mBones + 1));
        for (size_t s = 0; s < mSample.size(); ++s)
            for (int k = 0; k < mBones; ++k) grown[s * (size_t)(mBones + 1) + (size_t)k] = X(s, k);
        mX = std::move(grown);
        return mBones++;
    }

    bool Split() {
        std::vector<double> boneError((size_t)mBones, 0.0);
        // the bone with the largest summed error; once the mean is good, the one where the worst positions are
        const bool byMean = mRms > mOptions.targetRms;
        for (size_t i = 0; i < mN; ++i)
            for (int k = 0; k < mW[i].count; ++k)
                boneError[(size_t)mW[i].bone[k]] += mW[i].weight[k] * (byMean ? mPositionError[i] : mPositionMax[i] * mPositionMax[i]);
        std::vector<int> order((size_t)mBones);
        for (int b = 0; b < mBones; ++b) order[(size_t)b] = b;
        std::stable_sort(order.begin(), order.end(), [&](int x, int y) { return boneError[(size_t)x] > boneError[(size_t)y]; });
        for (int b : order) {
            if (b < mGroups) continue;
            const std::vector<size_t> members = Dominated(b);
            if (members.size() < 2 * kMinPositions) continue;
            Random random(mOptions.seed + (uint32_t)mBones);
            std::vector<int> half;
            KMeans(mPaths, mDims, members, 2, half, random);
            std::vector<size_t> first, second;
            for (size_t j = 0; j < members.size(); ++j) (half[j] ? second : first).push_back(members[j]);
            if (first.size() < (size_t)kMinPositions || second.size() < (size_t)kMinPositions) continue;
            // grow the transforms by one bone
            const int newBone = GrowBone();
            FitRigid(b, first);
            FitRigid(newBone, second);
            for (size_t i : second)
                if (mFixedGroup[i] < 0) SetSingle(i, newBone);
            ForceGroups();
            ComputeReconstruction();
            return true;
        }
        return false;
    }

    // ------------------------------------------------------------------------------------- the end
    void SolveAllFrames() {
        const size_t frames = mAll.size();
        mXAll.assign(frames * (size_t)mBones, Rigid());
        const size_t step = (size_t)std::max(1, mOptions.frameStep);
        // the sampled frames keep their bones; the others start from a weighted rigid fit of each bone's positions
        std::vector<std::vector<std::pair<size_t, double>>> influenced((size_t)mBones);
        for (size_t i = 0; i < mN; ++i)
            for (int k = 0; k < mW[i].count; ++k)
                if (mW[i].weight[k] > 0) influenced[(size_t)mW[i].bone[k]].push_back({i, mW[i].weight[k]});
        ParallelFor(frames, [&](size_t f) {
            const size_t s = std::min(mSample.size() - 1, (f + step / 2) / step);
            for (int b = 0; b < mBones; ++b) {
                Rigid& x = mXAll[f * (size_t)mBones + (size_t)b];
                x = X(s, b);
                if (f % step == 0) continue;
                RigidFit fit;
                double q[3];
                for (const auto& [i, w] : influenced[(size_t)b]) {
                    const float* v = mAll[f] + i * 3;
                    const double a = std::sqrt(w);   // sum w |q - (R p + T)|^2 = sum |a q - a (R p + T)|^2
                    q[0] = a * v[0], q[1] = a * v[1], q[2] = a * v[2];
                    fit.Add(Rest(i), q, a);
                }
                fit.Solve(x);
            }
        });
        std::vector<double> recon(frames * mN * 3, 0.0);
        auto reconstruct = [&] {
            std::fill(recon.begin(), recon.end(), 0.0);
            ParallelFor(frames, [&](size_t f) {
                double o[3];
                for (size_t i = 0; i < mN; ++i) {
                    double* r = &recon[(f * mN + i) * 3];
                    for (int k = 0; k < mW[i].count; ++k) {
                        Transform(mXAll[f * (size_t)mBones + (size_t)mW[i].bone[k]], Rest(i), o);
                        for (int c = 0; c < 3; ++c) r[c] += mW[i].weight[k] * o[c];
                    }
                }
            });
        };
        reconstruct();
        for (int sweep = 0; sweep < 6; ++sweep) {
            UpdateBones(mXAll, mAll, recon);
            reconstruct();
        }
    }

    /// Step 4: joints and the bones' tree.
    void BuildHierarchy(RecoveredSkin& out) {
        const size_t B = (size_t)mBones, frames = mAll.size();
        const size_t step = std::max<size_t>(1, frames / 400);
        // how much weight two bones share (neighbours) and where
        std::vector<double> shared(B * B, 0.0), sharedCentre(B * B * 3, 0.0);
        for (size_t i = 0; i < mN; ++i)
            for (int a = 0; a < mW[i].count; ++a)
                for (int b = 0; b < mW[i].count; ++b) {
                    if (a == b) continue;
                    const double w = std::min(mW[i].weight[a], mW[i].weight[b]);
                    const size_t key = (size_t)mW[i].bone[a] * B + (size_t)mW[i].bone[b];
                    shared[key] += w;
                    for (int c = 0; c < 3; ++c) sharedCentre[key * 3 + c] += w * Rest(i)[c];
                }
        std::vector<double> centre(B * 3, 0.0), mass(B, 0.0);
        for (size_t i = 0; i < mN; ++i)
            for (int k = 0; k < mW[i].count; ++k) {
                const size_t b = (size_t)mW[i].bone[k];
                mass[b] += mW[i].weight[k];
                for (int c = 0; c < 3; ++c) centre[b * 3 + c] += mW[i].weight[k] * Rest(i)[c];
            }
        for (size_t b = 0; b < B; ++b)
            for (int c = 0; c < 3; ++c) centre[b * 3 + c] /= std::max(1e-9, mass[b]);

        // joint of a and b: the point that moves least differently under both, (sum D^T D + l I) c = l c0 - sum D^T dT
        std::vector<double> cost(B * B, 0.0), joint(B * B * 3, 0.0);
        ParallelFor(B, [&](size_t a) {
            for (size_t b = 0; b < B; ++b) {
                if (a == b) continue;
                double c0[3];
                const size_t key = a * B + b;
                if (shared[key] > 0)
                    for (int c = 0; c < 3; ++c) c0[c] = sharedCentre[key * 3 + c] / shared[key];
                else
                    for (int c = 0; c < 3; ++c) c0[c] = 0.5 * (centre[a * 3 + c] + centre[b * 3 + c]);
                double m[9] = {}, rhs[3] = {};
                size_t used = 0;
                for (size_t f = 0; f < frames; f += step, ++used) {
                    const Rigid& xa = mXAll[f * B + a];
                    const Rigid& xb = mXAll[f * B + b];
                    double d[9], dt[3];
                    for (int k = 0; k < 9; ++k) d[k] = xa.r[k] - xb.r[k];
                    for (int k = 0; k < 3; ++k) dt[k] = xa.t[k] - xb.t[k];
                    for (int r = 0; r < 3; ++r) {
                        for (int c = 0; c < 3; ++c)
                            for (int k = 0; k < 3; ++k) m[r * 3 + c] += d[k * 3 + r] * d[k * 3 + c];
                        for (int k = 0; k < 3; ++k) rhs[r] -= d[k * 3 + r] * dt[k];
                    }
                }
                const double lambda = 1e-3 * (double)used;
                for (int r = 0; r < 3; ++r) {
                    m[r * 3 + r] += lambda;
                    rhs[r] += lambda * c0[r];
                }
                if (!SolveLinear(m, rhs, 3))
                    for (int c = 0; c < 3; ++c) rhs[c] = c0[c];
                double e = 0;
                for (size_t f = 0; f < frames; f += step) {
                    const Rigid& xa = mXAll[f * B + a];
                    const Rigid& xb = mXAll[f * B + b];
                    double pa[3], pb[3];
                    const float point[3] = {(float)rhs[0], (float)rhs[1], (float)rhs[2]};
                    Transform(xa, point, pa);
                    Transform(xb, point, pb);
                    e += (pa[0] - pb[0]) * (pa[0] - pb[0]) + (pa[1] - pb[1]) * (pa[1] - pb[1]) + (pa[2] - pb[2]) * (pa[2] - pb[2]);
                }
                cost[key] = std::sqrt(e / (double)std::max<size_t>(1, used));
                // bones that share no position are joined only if nothing else connects them
                if (shared[key] + shared[b * B + a] <= 0) cost[key] += 1.0;
                for (int c = 0; c < 3; ++c) joint[key * 3 + c] = rhs[c];
            }
        });

        // the root: the bone of the position nearest to the model's centre at hip height
        float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
        for (size_t i = 0; i < mN; ++i)
            for (int c = 0; c < 3; ++c) lo[c] = std::min(lo[c], Rest(i)[c]), hi[c] = std::max(hi[c], Rest(i)[c]);
        const double hip[3] = {0.5 * (lo[0] + hi[0]), lo[1] + 0.53 * (hi[1] - lo[1]), 0.5 * (lo[2] + hi[2])};
        size_t nearest = 0;
        double nearestDistance = std::numeric_limits<double>::max();
        for (size_t i = 0; i < mN; ++i) {
            const double d = (Rest(i)[0] - hip[0]) * (Rest(i)[0] - hip[0]) + (Rest(i)[1] - hip[1]) * (Rest(i)[1] - hip[1]) +
                             (Rest(i)[2] - hip[2]) * (Rest(i)[2] - hip[2]);
            if (d < nearestDistance) nearestDistance = d, nearest = i;
        }
        int root = mW[nearest].bone[0];
        for (int k = 1; k < mW[nearest].count; ++k)
            if (mW[nearest].weight[k] > mW[nearest].weight[0]) root = mW[nearest].bone[k];

        // Prim's minimum spanning tree from the root (cost of an edge: the joint's residual, symmetric by the mean)
        out.bones.assign(B, SkinBone());
        std::vector<bool> inTree(B, false);
        std::vector<double> bestCost(B, std::numeric_limits<double>::max());
        std::vector<int> bestParent(B, -1);
        bestCost[(size_t)root] = 0;
        for (size_t added = 0; added < B; ++added) {
            size_t next = B;
            for (size_t b = 0; b < B; ++b)
                if (!inTree[b] && (next == B || bestCost[b] < bestCost[next])) next = b;
            inTree[next] = true;
            SkinBone& bone = out.bones[next];
            bone.parent = bestParent[next];
            if (bone.parent < 0) {
                for (int c = 0; c < 3; ++c) bone.restPosition[c] = (float)hip[c];
            } else {
                const size_t key = (size_t)bone.parent * B + next;
                for (int c = 0; c < 3; ++c) bone.restPosition[c] = (float)joint[key * 3 + c];
            }
            for (size_t b = 0; b < B; ++b) {
                if (inTree[b]) continue;
                const double c = 0.5 * (cost[next * B + b] + cost[b * B + next]);
                if (c < bestCost[b]) bestCost[b] = c, bestParent[b] = (int)next;
            }
        }
    }

    void Output(RecoveredSkin& out) {
        out = RecoveredSkin();
        const size_t B = (size_t)mBones, frames = mAll.size();
        BuildHierarchy(out);
        out.rest = mBind;
        out.boneIndex.assign(mN * kInfluences, 0);
        out.boneWeight.assign(mN * kInfluences, 0.f);
        for (size_t i = 0; i < mN; ++i) {
            const Influence& w = mW[i];
            double sum = 0;
            for (int k = 0; k < w.count; ++k) sum += w.weight[k];
            for (int k = 0; k < w.count; ++k) {
                out.boneIndex[i * kInfluences + (size_t)k] = (uint8_t)w.bone[k];
                out.boneWeight[i * kInfluences + (size_t)k] = (float)(w.weight[k] / std::max(1e-12, sum));
            }
        }
        out.poses.resize(frames * B);
        for (size_t f = 0; f < frames; ++f)
            for (size_t b = 0; b < B; ++b) out.poses[f * B + b] = PoseOf(mXAll[f * B + b]);
        for (int g = 0; g < mGroups; ++g) out.groupBone.push_back(g);

        // the error as the decoded skin plays it (quaternions in floats), not as the solver had it
        std::vector<float> skinned(mN * 3);
        double total = 0;
        out.positionRms.assign(mN, 0.f);
        out.positionMax.assign(mN, 0.f);
        std::vector<double> perPosition(mN, 0.0);
        for (size_t f = 0; f < frames; ++f) {
            ApplySkin(out, mBind.data(), mN, f, skinned.data());
            for (size_t i = 0; i < mN; ++i) {
                const float* v = mAll[f] + i * 3;
                const double dx = skinned[i * 3] - v[0], dy = skinned[i * 3 + 1] - v[1], dz = skinned[i * 3 + 2] - v[2];
                const double e = dx * dx + dy * dy + dz * dz;
                total += e;
                perPosition[i] += e;
                out.positionMax[i] = std::max(out.positionMax[i], (float)std::sqrt(e));
                if (e > (double)out.maxError * out.maxError) {
                    out.maxError = (float)std::sqrt(e);
                    out.worstPosition = i;
                }
            }
        }
        out.rmsError = (float)std::sqrt(total / (double)std::max<size_t>(1, frames * mN));
        for (size_t i = 0; i < mN; ++i) out.positionRms[i] = (float)std::sqrt(perPosition[i] / (double)std::max<size_t>(1, frames));
    }

    const float* mRest;                    // the model's rest pose
    size_t mN;
    const std::vector<const float*>& mAll;
    SkinOptions mOptions;
    std::vector<float> mBind;              // the rest pose the bones fit: the model's, with misfits moved (UpdateRest)
    std::vector<size_t> mSample;           // frames of steps 1 - 3
    std::vector<int> mFixedGroup;          // per position: its rigid group or -1
    int mBones = 0;
    int mGroups = 0;                       // bones 0 .. mGroups - 1 belong to the rigid groups
    std::vector<Rigid> mX;                 // sampled frames x bones
    std::vector<Rigid> mXAll;              // all frames x bones (the end)
    std::vector<Influence> mW;
    std::vector<double> mRecon;            // sampled frames x positions x 3
    std::vector<double> mPositionError;    // squared, summed over the sampled frames
    std::vector<double> mPositionMax;      // squared, the worst sampled frame
    float mMax = 0;
    std::vector<float> mPaths;
    size_t mDims = 0;
    float mRms = 0;
};

}  // namespace

namespace {

SkinPose PoseOf(const Rigid& x) {
    SkinPose pose;
    const double* m = x.r;
    const double trace = m[0] + m[4] + m[8];
    double q[4];
    if (trace > 0) {   // rotation matrix to quaternion (Shepperd)
        const double s = std::sqrt(trace + 1.0) * 2;
        q[3] = 0.25 * s, q[0] = (m[7] - m[5]) / s, q[1] = (m[2] - m[6]) / s, q[2] = (m[3] - m[1]) / s;
    } else if (m[0] > m[4] && m[0] > m[8]) {
        const double s = std::sqrt(1.0 + m[0] - m[4] - m[8]) * 2;
        q[3] = (m[7] - m[5]) / s, q[0] = 0.25 * s, q[1] = (m[1] + m[3]) / s, q[2] = (m[2] + m[6]) / s;
    } else if (m[4] > m[8]) {
        const double s = std::sqrt(1.0 + m[4] - m[0] - m[8]) * 2;
        q[3] = (m[2] - m[6]) / s, q[0] = (m[1] + m[3]) / s, q[1] = 0.25 * s, q[2] = (m[5] + m[7]) / s;
    } else {
        const double s = std::sqrt(1.0 + m[8] - m[0] - m[4]) * 2;
        q[3] = (m[3] - m[1]) / s, q[0] = (m[2] + m[6]) / s, q[1] = (m[5] + m[7]) / s, q[2] = 0.25 * s;
    }
    const double l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int k = 0; k < 4; ++k) pose.rotation[k] = (float)(q[k] / l);
    for (int k = 0; k < 3; ++k) pose.translation[k] = (float)x.t[k];
    return pose;
}

}  // namespace

SkinPose FitRigidPose(const float* rest, const float* target, const uint32_t* indices, size_t count) {
    RigidFit fit;
    double q[3];
    for (size_t k = 0; k < count; ++k) {
        const float* v = target + (size_t)indices[k] * 3;
        q[0] = v[0], q[1] = v[1], q[2] = v[2];
        fit.Add(rest + (size_t)indices[k] * 3, q, 1.0);
    }
    Rigid x;
    fit.Solve(x);
    return PoseOf(x);
}

void SkinPoseMatrix(const SkinPose& pose, float m[12]) {
    const float x = pose.rotation[0], y = pose.rotation[1], z = pose.rotation[2], w = pose.rotation[3];
    m[0] = 1 - 2 * (y * y + z * z), m[1] = 2 * (x * y - z * w), m[2] = 2 * (x * z + y * w), m[3] = pose.translation[0];
    m[4] = 2 * (x * y + z * w), m[5] = 1 - 2 * (x * x + z * z), m[6] = 2 * (y * z - x * w), m[7] = pose.translation[1];
    m[8] = 2 * (x * z - y * w), m[9] = 2 * (y * z + x * w), m[10] = 1 - 2 * (x * x + y * y), m[11] = pose.translation[2];
}

void ApplySkin(const RecoveredSkin& skin, const float* rest, size_t positions, size_t frame, float* out) {
    const size_t B = skin.bones.size();
    std::vector<float> matrices(B * 12);
    for (size_t b = 0; b < B; ++b) SkinPoseMatrix(skin.poses[frame * B + b], &matrices[b * 12]);
    for (size_t i = 0; i < positions; ++i) {
        const float* p = rest + i * 3;
        float o[3] = {0, 0, 0};
        for (int k = 0; k < kInfluences; ++k) {
            const float w = skin.boneWeight[i * kInfluences + (size_t)k];
            if (w <= 0) continue;
            const float* m = &matrices[(size_t)skin.boneIndex[i * kInfluences + (size_t)k] * 12];
            o[0] += w * (m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3]);
            o[1] += w * (m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7]);
            o[2] += w * (m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11]);
        }
        std::memcpy(out + i * 3, o, sizeof(o));
    }
}

bool DecomposeSkin(const float* rest, size_t positions, const std::vector<const float*>& keyFrames,
                   const SkinOptions& options, RecoveredSkin& out) {
    out = RecoveredSkin();
    if (!rest || positions == 0 || keyFrames.empty()) return false;
    Decomposer decomposer(rest, positions, keyFrames, options);
    decomposer.Run(out);
    return true;
}

}  // namespace reborn
