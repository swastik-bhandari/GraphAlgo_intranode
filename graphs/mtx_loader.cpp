#include "mtx_loader.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace gah {

namespace {

std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return s;
}

[[noreturn]] void fail(const std::string& path, const std::string& msg) {
    throw std::runtime_error("mtx loader (" + path + "): " + msg);
}

}  // namespace

MtxData load_mtx(const std::string& path) {
    std::ifstream in(path);
    if (!in) fail(path, "cannot open file");

    std::string line;
    if (!std::getline(in, line)) fail(path, "empty file");

    // --- Banner: %%MatrixMarket matrix coordinate <field> <symmetry> -------
    {
        std::istringstream hs(to_lower(line));
        std::string banner, object, format, field, symmetry;
        hs >> banner >> object >> format >> field >> symmetry;
        if (banner != "%%matrixmarket")
            fail(path, "missing %%MatrixMarket banner");
        if (object != "matrix")
            fail(path, "unsupported object '" + object + "' (need matrix)");
        if (format != "coordinate")
            fail(path, "only 'coordinate' format supported, got '" + format + "'");

        MtxData meta;
        meta.pattern = (field == "pattern");
        if (symmetry == "symmetric" || symmetry == "hermitian" ||
            symmetry == "skew-symmetric") {
            meta.symmetric = true;
        } else if (symmetry == "general" || symmetry.empty()) {
            meta.symmetric = false;
        } else {
            fail(path, "unsupported symmetry '" + symmetry + "'");
        }

        // --- Skip comments / blank lines to the dimension line -------------
        VertexId rows = 0, cols = 0;
        EdgeIndex nnz = 0;
        bool got_dims = false;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '%') continue;
            std::istringstream ds(line);
            if (!(ds >> rows >> cols >> nnz))
                fail(path, "malformed dimension line: '" + line + "'");
            got_dims = true;
            break;
        }
        if (!got_dims) fail(path, "missing dimension line");
        if (rows != cols)
            fail(path, "matrix is not square (" + std::to_string(rows) + "x" +
                           std::to_string(cols) + "); not a graph");

        meta.n = rows;
        meta.rows.reserve(static_cast<std::size_t>(nnz));
        meta.cols.reserve(static_cast<std::size_t>(nnz));

        // --- Entries: "row col [value...]", 1-based -----------------------
        EdgeIndex read = 0;
        while (read < nnz && std::getline(in, line)) {
            if (line.empty() || line[0] == '%') continue;
            std::istringstream es(line);
            VertexId i = 0, j = 0;
            if (!(es >> i >> j))
                fail(path, "malformed entry: '" + line + "'");
            // value field (if any) is intentionally ignored.
            if (i < 1 || i > rows || j < 1 || j > cols)
                fail(path, "entry index out of range: '" + line + "'");
            ++read;
            if (i == j) {  // drop self-loop
                ++meta.self_loops;
                continue;
            }
            meta.rows.push_back(i - 1);
            meta.cols.push_back(j - 1);
        }
        if (read < nnz)
            fail(path, "file ended early: expected " + std::to_string(nnz) +
                           " entries, got " + std::to_string(read));

        return meta;
    }
}

}  // namespace gah
