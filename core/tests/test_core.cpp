#include "constraints/constraints.hpp"
#include "core/json_io.hpp"
#include "core/types.hpp"
#include "geometry/collision.hpp"
#include "geometry/decomposition.hpp"
#include "geometry/piece.hpp"
#include "geometry/polygon.hpp"
#include "geometry/vec2.hpp"
#include "geometry/verifier.hpp"
#include "strategies/constructive.hpp"
#include "strategies/solver_engine.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace nesting;

namespace {

int g_passed = 0;
int g_failed = 0;

#define CHECK(cond, msg)                                                                           \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::cerr << "[FAIL] " << __func__ << ":" << __LINE__ << " -> " << (msg) << "\n";     \
            ++g_failed;                                                                            \
            return;                                                                                \
        }                                                                                          \
    } while (0)

void pass_test(const char* name) {
    ++g_passed;
    std::cout << "[PASS] " << name << "\n";
}

// Helper: build random convex polygon (3..12 vertices) centered near (cx, cy)
TransformedPiece::WorldPart make_random_convex(std::mt19937_64& rng, double cx, double cy, double rad) {
    std::uniform_int_distribution<int> nv_dist(3, 10);
    std::uniform_real_distribution<double> ang_dist(0.0, kTwoPi);
    std::uniform_real_distribution<double> r_dist(rad * 0.4, rad);

    int nv = nv_dist(rng);
    std::vector<double> angs(nv);
    for (int i = 0; i < nv; ++i) angs[i] = ang_dist(rng);
    std::sort(angs.begin(), angs.end());

    std::vector<Vec2> pts;
    for (double a : angs) {
        double r = r_dist(rng);
        pts.push_back({cx + r * std::cos(a), cy + r * std::sin(a)});
    }
    auto hull = geom::convex_hull_ccw(pts);
    if (hull.size() < 3) {
        hull = {{cx - 1.0, cy - 1.0}, {cx + 1.0, cy - 1.0}, {cx, cy + 1.0}};
    }
    TransformedPiece::WorldPart wp;
    wp.verts = hull;
    wp.centroid = geom::polygon_centroid(hull);
    double mr2 = 0.0;
    for (const auto& v : hull) {
        wp.aabb.expand(v);
        mr2 = std::max(mr2, geom::dist2(wp.centroid, v));
    }
    wp.radius = std::sqrt(mr2);
    return wp;
}

void test_gjk_sat_vs_exact_oracle() {
    std::mt19937_64 rng(2026);
    std::uniform_real_distribution<double> pos(-25.0, 25.0);
    std::uniform_real_distribution<double> rad(3.0, 15.0);
    const double g = 1.0002;

    int collisions = 0;
    int near_misses = 0;
    for (int trial = 0; trial < 2000; ++trial) {
        auto a = make_random_convex(rng, pos(rng), pos(rng), rad(rng));
        auto b = make_random_convex(rng, pos(rng), pos(rng), rad(rng));

        auto res = geom::convex_convex_collision(a, b, g);
        double exact_d = geom::exact_polygon_polygon_distance(a.verts, b.verts);

        if (exact_d < g - 1e-6) {
            CHECK(res.collides, "GJK missed collision where exact_d < g");
            ++collisions;
            // Verify separation vector actually separates when translated by (violation + 1e-3)
            TransformedPiece::WorldPart a_moved = a;
            Vec2 shift = res.sep_dir * (res.violation + 1e-3);
            a_moved.centroid += shift;
            a_moved.aabb = AABB{};
            for (auto& v : a_moved.verts) {
                v += shift;
                a_moved.aabb.expand(v);
            }
            double sep_d = geom::exact_polygon_polygon_distance(a_moved.verts, b.verts);
            CHECK(sep_d >= g - 1e-4, "MTV separation shift did not separate convex parts to >= g");
        } else if (exact_d > g + 1e-6) {
            CHECK(!res.collides, "GJK false positive where exact_d > g");
            if (exact_d < g + 2.0) ++near_misses;
        }
    }
    CHECK(collisions > 100 && near_misses > 10, "Insufficient random coverage in GJK oracle test");
    pass_test("test_gjk_sat_vs_exact_oracle (2000 pairs)");
}

void test_concave_decomposition_and_pocket_nesting() {
    // 1. U-shaped concave polygon (outer 200x200, deep 140x120 pocket opening to right!)
    RawPieceSpec u_shape;
    u_shape.id = "U_Cavity";
    u_shape.quantity = 1;
    u_shape.kind = ShapeKind::Polygon;
    u_shape.vertices = {
        {0, 0}, {200, 0}, {200, 40}, {60, 40},
        {60, 160}, {200, 160}, {200, 200}, {0, 200}
    };

    // 2. T-shape
    RawPieceSpec t_shape;
    t_shape.id = "T_Shape";
    t_shape.quantity = 1;
    t_shape.kind = ShapeKind::Polygon;
    t_shape.vertices = {
        {70, 0}, {130, 0}, {130, 140}, {200, 140},
        {200, 200}, {0, 200}, {0, 140}, {70, 140}
    };

    // 3. 5-pointed star (deeply concave)
    RawPieceSpec star;
    star.id = "Star5";
    star.quantity = 1;
    star.kind = ShapeKind::Polygon;
    for (int i = 0; i < 10; ++i) {
        double r = (i % 2 == 0) ? 100.0 : 38.0;
        double ang = i * (kTwoPi / 10.0);
        star.vertices.push_back({100.0 + r * std::cos(ang), 100.0 + r * std::sin(ang)});
    }

    for (const auto& raw : {u_shape, t_shape, star}) {
        PieceModel m = build_piece_model(0, raw);
        CHECK(m.is_concave, "Expected concave flag for L/T/U/Star");
        CHECK(!m.pockets.empty(), "Expected detected concave pockets");
        double sum_part_area = 0.0;
        for (const auto& p : m.parts) {
            CHECK(geom::is_convex_ccw(p.verts, 1e-8), "Decomposed part is not convex CCW");
            sum_part_area += geom::polygon_area(p.verts);
        }
        CHECK(std::abs(sum_part_area - m.area) < 1e-5, "Convex decomposition area mismatch!");
    }

    // Critical functional test: A sheet ONLY 205 x 205 mm holds BOTH the 200x200 U-shape AND
    // a 90x90 square (ONLY possible if the 90x90 square nests INSIDE the U-shape's 140x120 concave pocket!)
    ProblemSpec spec;
    spec.L = 205;
    spec.W = 205;
    RawPieceSpec small_sq;
    small_sq.id = "PocketSquare";
    small_sq.quantity = 1;
    small_sq.kind = ShapeKind::Polygon;
    small_sq.vertices = {{0, 0}, {90, 0}, {90, 90}, {0, 90}};
    spec.pieces = {u_shape, small_sq};

    SolverConfig cfg;
    cfg.time_limit_sec = 5.0;
    cfg.threads = 2;
    cfg.quiet = true;
    auto res = solve_problem(spec, cfg);
    CHECK(res.verified, "Concave pocket solution failed verification");
    CHECK(res.best_solution.n_sets == 1, "Failed to nest small square inside U-shape concave pocket!");
    CHECK(res.min_pair_distance >= 1.0, "Pocket nesting violated 1.0 mm clearance");

    // Also test nesting a Circle inside the U-shape's concave pocket on a tight 205x205 sheet!
    ProblemSpec spec_c;
    spec_c.L = 205;
    spec_c.W = 205;
    RawPieceSpec small_circ;
    small_circ.id = "PocketCircle";
    small_circ.quantity = 1;
    small_circ.kind = ShapeKind::Circle;
    small_circ.radius = 48;
    spec_c.pieces = {u_shape, small_circ};

    auto res_c = solve_problem(spec_c, cfg);
    CHECK(res_c.verified, "Circle-in-concave-pocket solution failed verification");
    CHECK(res_c.best_solution.n_sets == 1, "Failed to nest circle inside U-shape concave pocket!");
    CHECK(res_c.min_pair_distance >= 1.0, "Circle-in-pocket violated 1.0 mm clearance");

    pass_test("test_concave_decomposition_and_pocket_nesting");
}

void test_pure_circles() {
    ProblemSpec spec;
    spec.L = 500;
    spec.W = 300;
    RawPieceSpec c1;
    c1.id = "BigC"; c1.quantity = 1; c1.kind = ShapeKind::Circle; c1.radius = 50;
    RawPieceSpec c2;
    c2.id = "SmallC"; c2.quantity = 3; c2.kind = ShapeKind::Circle; c2.radius = 20;
    spec.pieces = {c1, c2};

    std::string out_path = (std::filesystem::temp_directory_path() / "test_pure_circles_out.json").string();
    SolverConfig cfg;
    cfg.output_path = out_path;
    cfg.time_limit_sec = 3.0;
    cfg.threads = 2;
    cfg.quiet = true;

    auto res = solve_problem(spec, cfg);
    CHECK(res.verified, "Pure circles solution failed verification");
    CHECK(res.best_solution.n_sets >= 8, "Expected >= 8 circle sets on 500x300 sheet");
    CHECK(res.min_pair_distance >= 1.0, "Pure circles clearance violation");

    // Verify output JSON uses "center" and NOT "vertices"
    {
        std::ifstream ifs(out_path);
        std::ostringstream oss;
        oss << ifs.rdbuf();
        std::string json = oss.str();
        CHECK(json.find("\"center\"") != std::string::npos, "Circle JSON missing 'center'");
        CHECK(json.find("\"vertices\"") == std::string::npos, "Pure circle JSON must not contain 'vertices'");
    }
    std::filesystem::remove(out_path);

    pass_test("test_pure_circles");
}

void test_mixed_circles_and_polygons() {
    std::string input_json = R"({
      "L": 800,
      "W": 400,
      "pieces": [
        {"id": "L1", "quantity": 1, "vertices": [[0,0],[120,0],[120,40],[40,40],[40,120],[0,120]]},
        {"id": "R1", "quantity": 2, "vertices": [[0,0],[60,0],[60,40],[0,40]]},
        {"id": "C1", "quantity": 2, "radius": 30}
      ]
    })";

    ProblemSpec spec = parse_problem_json_string(input_json);
    CHECK(spec.L == 800 && spec.W == 400 && spec.pieces.size() == 3, "Mixed JSON parse failed");
    CHECK(spec.pieces[2].kind == ShapeKind::Circle && spec.pieces[2].radius == 30, "Circle parse failed");

    std::string out_path = (std::filesystem::temp_directory_path() / "test_mixed_out.json").string();
    std::string prog_path = (std::filesystem::temp_directory_path() / "test_mixed_prog.jsonl").string();

    SolverConfig cfg;
    cfg.output_path = out_path;
    cfg.progress_jsonl_path = prog_path;
    cfg.time_limit_sec = 4.0;
    cfg.threads = 2;
    cfg.quiet = true;

    auto res = solve_problem(spec, cfg);
    CHECK(res.verified, "Mixed solution failed verification");
    CHECK(res.best_solution.n_sets >= 12, "Expected high packing density on mixed set");
    CHECK(res.min_pair_distance >= 1.0, "Mixed clearance violation");

    // Verify JSON output contains both "vertices" and "center"
    {
        std::ifstream ifs(out_path);
        std::ostringstream oss;
        oss << ifs.rdbuf();
        std::string s = oss.str();
        CHECK(s.find("\"vertices\"") != std::string::npos, "Mixed output missing vertices");
        CHECK(s.find("\"center\"") != std::string::npos, "Mixed output missing center");
    }
    // Verify progress JSONL contains valid lines and ends with is_final: true
    {
        std::ifstream ifs(prog_path);
        std::string line, last_line;
        int lines = 0;
        while (std::getline(ifs, line)) {
            if (!line.empty()) { last_line = line; ++lines; }
        }
        CHECK(lines >= 1, "Progress JSONL empty");
        CHECK(last_line.find("\"is_final\": true") != std::string::npos, "Progress JSONL missing is_final: true");
    }
    std::filesystem::remove(out_path);
    std::filesystem::remove(prog_path);

    pass_test("test_mixed_circles_and_polygons");
}

void test_256_vertex_polygon() {
    // 256-vertex wavy concave gear polygon
    ProblemSpec spec;
    spec.L = 900;
    spec.W = 500;
    RawPieceSpec gear;
    gear.id = "Gear256";
    gear.quantity = 1;
    gear.kind = ShapeKind::Polygon;
    for (int i = 0; i < 256; ++i) {
        double ang = i * (kTwoPi / 256.0);
        double r = 75.0 + 18.0 * std::sin(8.0 * ang) + 6.0 * std::cos(16.0 * ang);
        gear.vertices.push_back({100.0 + r * std::cos(ang), 100.0 + r * std::sin(ang)});
    }
    spec.pieces = {gear};

    SolverConfig cfg;
    cfg.time_limit_sec = 4.0;
    cfg.threads = 2;
    cfg.quiet = true;

    auto res = solve_problem(spec, cfg);
    CHECK(res.verified, "256-vertex polygon solution failed verification");
    CHECK(res.best_solution.n_sets >= 10, "Expected >= 10 256-vertex gears on 900x500");
    CHECK(res.max_rigid_error < 1e-7, "256-vertex rigid error too large");
    CHECK(res.min_pair_distance >= 1.0, "256-vertex clearance violation");

    // Verify exact 256 vertex count preserved
    PieceModel m = build_piece_model(0, gear);
    auto wv = m.world_orig_vertices(res.best_solution.items[0].pose);
    CHECK(wv.size() == 256, "256-vertex count not preserved!");

    pass_test("test_256_vertex_polygon");
}

void test_n_zero_cases() {
    // Case A: Polygon too large for sheet
    ProblemSpec spec1;
    spec1.L = 100;
    spec1.W = 100;
    RawPieceSpec huge;
    huge.id = "HugeRect"; huge.quantity = 1; huge.kind = ShapeKind::Polygon;
    huge.vertices = {{0, 0}, {150, 0}, {150, 150}, {0, 150}};
    spec1.pieces = {huge};

    std::string out_path = (std::filesystem::temp_directory_path() / "test_n0_out.json").string();
    SolverConfig cfg;
    cfg.output_path = out_path;
    cfg.time_limit_sec = 2.0;
    cfg.threads = 1;
    cfg.quiet = true;

    auto res1 = solve_problem(spec1, cfg);
    CHECK(res1.verified && res1.best_solution.n_sets == 0, "Expected verified n=0 for oversized polygon");
    CHECK(res1.elapsed_sec < 0.5, "n=0 should terminate instantaneously");

    {
        std::ifstream ifs(out_path);
        std::ostringstream oss;
        oss << ifs.rdbuf();
        std::string s = oss.str();
        CHECK(s.find("\"placements\": []") != std::string::npos, "n=0 output must be {\"placements\": []}");
    }
    std::filesystem::remove(out_path);

    // Case B: Circle diameter > W
    ProblemSpec spec2;
    spec2.L = 500;
    spec2.W = 100;
    RawPieceSpec big_c;
    big_c.id = "BigCirc"; big_c.quantity = 1; big_c.kind = ShapeKind::Circle; big_c.radius = 51;
    spec2.pieces = {big_c};
    cfg.output_path.clear();
    auto res2 = solve_problem(spec2, cfg);
    CHECK(res2.verified && res2.best_solution.n_sets == 0, "Expected verified n=0 for oversized circle");

    // Case C: Two 60x60 squares per set on a 100x100 sheet (each fits alone, pair cannot!)
    ProblemSpec spec3;
    spec3.L = 100;
    spec3.W = 100;
    RawPieceSpec sq60;
    sq60.id = "Sq60"; sq60.quantity = 2; sq60.kind = ShapeKind::Polygon;
    sq60.vertices = {{0, 0}, {60, 0}, {60, 60}, {0, 60}};
    spec3.pieces = {sq60};
    auto res3 = solve_problem(spec3, cfg);
    CHECK(res3.verified && res3.best_solution.n_sets == 0, "Expected verified n=0 when 2 squares cannot fit");

    pass_test("test_n_zero_cases");
}

void test_collinear_vertices() {
    // Rectangle with 16 vertices (multiple collinear vertices on every edge)
    ProblemSpec spec;
    spec.L = 400;
    spec.W = 250;
    RawPieceSpec col_rect;
    col_rect.id = "CollinearRect";
    col_rect.quantity = 2;
    col_rect.kind = ShapeKind::Polygon;
    col_rect.vertices = {
        {0, 0}, {25, 0}, {50, 0}, {75, 0}, {100, 0},
        {100, 20}, {100, 40}, {100, 60},
        {75, 60}, {50, 60}, {25, 60}, {0, 60},
        {0, 45}, {0, 30}, {0, 15}
    };
    spec.pieces = {col_rect};

    PieceModel m = build_piece_model(0, col_rect);
    CHECK(m.orig_verts.size() == 15, "Original vertex count must remain 15");
    CHECK(m.local_clean_ccw.size() == 4, "Cleaned polygon should reduce 15 collinear verts to 4");
    CHECK(m.parts.size() == 1, "Rectangle should decompose into 1 convex part");

    SolverConfig cfg;
    cfg.time_limit_sec = 3.0;
    cfg.threads = 1; // also explicitly verify --threads 1 mode!
    cfg.quiet = true;

    auto res = solve_problem(spec, cfg);
    CHECK(res.verified, "Collinear vertices solution failed verification");
    CHECK(res.best_solution.n_sets >= 6, "Expected >= 6 sets of two 100x60 rectangles on 400x250");
    CHECK(res.max_rigid_error < 1e-7, "Collinear vertices rigid fit error too large");
    CHECK(res.min_pair_distance >= 1.0, "Collinear vertices clearance violation");

    auto out_v = m.world_orig_vertices(res.best_solution.items[0].pose);
    CHECK(out_v.size() == 15, "Output must preserve all 15 original vertices in order!");

    pass_test("test_collinear_vertices (and threads=1)");
}

void test_single_thread_and_strategies() {
    ProblemSpec spec;
    spec.L = 500;
    spec.W = 300;
    RawPieceSpec p1;
    p1.id = "Trap"; p1.quantity = 2; p1.kind = ShapeKind::Polygon;
    p1.vertices = {{0, 0}, {110, 0}, {80, 60}, {20, 60}};
    RawPieceSpec p2;
    p2.id = "Disc"; p2.quantity = 1; p2.kind = ShapeKind::Circle; p2.radius = 22;
    spec.pieces = {p1, p2};

    for (StrategyMode mode : {StrategyMode::Fast, StrategyMode::Block, StrategyMode::Gls, StrategyMode::Auto}) {
        SolverConfig cfg;
        cfg.strategy = mode;
        cfg.time_limit_sec = 2.0;
        cfg.threads = 1;
        cfg.quiet = true;
        auto res = solve_problem(spec, cfg);
        CHECK(res.verified, "Strategy mode failed verification");
        CHECK(res.best_solution.n_sets >= 8, "Strategy mode produced weak packing");
        CHECK(res.min_pair_distance >= 1.0, "Strategy mode violated clearance");
    }
    pass_test("test_single_thread_and_strategies (fast/block/gls/auto)");
}

void test_verifier_strict_checks() {
    // 1. Symmetric square & collinear polygon rigid-fit check + flip rejection + contiguous set_id check
    ProblemSpec spec;
    spec.L = 300;
    spec.W = 200;
    RawPieceSpec sq;
    sq.id = "SymSq"; sq.quantity = 1; sq.kind = ShapeKind::Polygon;
    sq.vertices = {{0, 0}, {25, 0}, {50, 0}, {50, 50}, {25, 50}, {0, 50}};
    spec.pieces = {sq};

    std::vector<PieceModel> models = {build_piece_model(0, sq)};

    // Valid 2 sets with contiguous set_id 1, 2 and clearance >= 1.0 mm
    Solution valid_sol;
    valid_sol.n_sets = 2;
    valid_sol.items = {
        {0, 1, {40.0, 40.0, 0.37}},
        {0, 2, {120.0, 40.0, 1.5707963268}}
    };
    auto r_ok = verify_solution_exact(spec, models, valid_sol, 1.0, true);
    CHECK(r_ok.valid && r_ok.max_rigid_error < 1e-8, "Valid symmetric+collinear solution should pass verifier");

    // Non-contiguous set_id (1, 3 skipping 2) MUST FAIL!
    Solution bad_sid = valid_sol;
    bad_sid.items[1].set_id = 3;
    auto r_sid = verify_solution_exact(spec, models, bad_sid, 1.0, true);
    CHECK(!r_sid.valid, "Verifier must reject non-contiguous set_id (1, 3)");

    // Clearance violation (0.99 mm < 1.0 mm) MUST FAIL!
    Solution bad_dist;
    bad_dist.n_sets = 2;
    bad_dist.items = {
        {0, 1, {25.1, 25.1, 0.0}},
        {0, 2, {76.09, 25.1, 0.0}} // gap = 76.09 - 25 - (25.1 + 25) = 0.99 mm < 1.0 mm!
    };
    auto r_dist = verify_solution_exact(spec, models, bad_dist, 1.0, true);
    CHECK(!r_dist.valid, "Verifier must reject 0.99 mm clearance violation");

    // Reflection/Flip check: reversing vertex order of piece model MUST FAIL!
    std::vector<PieceModel> flipped_models = models;
    std::reverse(flipped_models[0].local_orig_verts.begin(), flipped_models[0].local_orig_verts.end());
    auto r_flip = verify_solution_exact(spec, flipped_models, valid_sol, 1.0, true);
    CHECK(!r_flip.valid, "Verifier must reject reflected/flipped polygon");

    pass_test("test_verifier_strict_checks (rigid, flip, set_id 1..n, clearance)");
}

void test_ortho90_rotation_mode() {
    // 1. Mixed concave L-shape + circle under Ortho90 mode: every polygon must have angle in {0, 90, 180, 270} deg
    ProblemSpec spec;
    spec.L = 1200.0;
    spec.W = 600.0;
    RawPieceSpec lshape;
    lshape.id = "L1";
    lshape.quantity = 2;
    lshape.kind = ShapeKind::Polygon;
    lshape.vertices = {{0,0}, {180,0}, {180,55}, {55,55}, {55,160}, {0,160}};
    RawPieceSpec circ;
    circ.id = "C1";
    circ.quantity = 1;
    circ.kind = ShapeKind::Circle;
    circ.radius = 40.0;
    spec.pieces = {lshape, circ};

    SolverConfig cfg;
    cfg.output_path = "build/test_ortho90_out.json";
    cfg.time_limit_sec = 2.0;
    cfg.threads = 2;
    cfg.strategy = StrategyMode::Auto;
    cfg.rotation_mode = RotationMode::Ortho90;
    cfg.quiet = true;

    auto res = solve_problem(spec, cfg);
    CHECK(res.verified && res.best_solution.n_sets >= 4, "Ortho90 should pack >= 4 valid sets on L1+C1");

    RotationPolicy ortho_pol;
    ortho_pol.set_discrete_angles({0.0, kPi * 0.5, kPi, kPi * 1.5});
    for (const auto& it : res.best_solution.items) {
        if (spec.pieces[it.piece_type].kind == ShapeKind::Polygon) {
            CHECK(ortho_pol.is_allowed(it.pose.theta), "Every polygon in Ortho90 mode must use {0,90,180,270} deg");
        }
    }

    // 2. Diagonal-only bar (length 1150, width 40 in 1000x1000 square): fits at 45 deg in Free, must return n=0 in Ortho90!
    ProblemSpec diag;
    diag.L = 1000.0;
    diag.W = 1000.0;
    RawPieceSpec bar;
    bar.id = "DIAG_BAR";
    bar.quantity = 1;
    bar.kind = ShapeKind::Polygon;
    bar.vertices = {{0,0}, {1150,0}, {1150,40}, {0,40}};
    diag.pieces = {bar};

    SolverConfig cfg_ortho = cfg;
    cfg_ortho.output_path = "build/test_ortho90_diag_out.json";
    cfg_ortho.time_limit_sec = 1.0;
    auto r_ortho = solve_problem(diag, cfg_ortho);
    CHECK(r_ortho.verified && r_ortho.best_solution.n_sets == 0, "Diagonal-only bar must return n=0 in Ortho90 mode");

    SolverConfig cfg_free = cfg_ortho;
    cfg_free.rotation_mode = RotationMode::Free;
    cfg_free.output_path = "build/test_free_diag_out.json";
    auto r_free = solve_problem(diag, cfg_free);
    CHECK(r_free.verified && r_free.best_solution.n_sets >= 1, "Diagonal-only bar must fit n>=1 in Free 360 mode");

    std::remove("build/test_ortho90_out.json");
    std::remove("build/test_ortho90_diag_out.json");
    std::remove("build/test_free_diag_out.json");

    pass_test("test_ortho90_rotation_mode (discrete 90-deg lock + diagonal-bar contrast)");
}

} // namespace

int main() {
    std::cout << "=== Running IT Hackathon 2026 Core Solver Unit Tests ===\n";
    test_gjk_sat_vs_exact_oracle();
    test_concave_decomposition_and_pocket_nesting();
    test_pure_circles();
    test_mixed_circles_and_polygons();
    test_256_vertex_polygon();
    test_n_zero_cases();
    test_collinear_vertices();
    test_single_thread_and_strategies();
    test_verifier_strict_checks();
    test_ortho90_rotation_mode();

    std::cout << "\nSummary: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
