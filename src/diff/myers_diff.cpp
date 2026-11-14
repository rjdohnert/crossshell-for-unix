/*
 * Copyright (c) 2025, R. J. Dohnert
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice, this
 *    list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *
 * 3. Neither the name of the copyright holder nor the names of its
 *    contributors may be used to endorse or promote products derived from
 *    this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 * CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "myers_diff.hpp"
#include <algorithm>
#include <cstdint>

namespace DiffUtil {

std::vector<EditItem> MyersDiff::compute(const std::vector<std::string>& a, const std::vector<std::string>& b) {
    std::vector<EditItem> edits;
    edits.reserve(a.size() + b.size());
    compute_recursive(a, 0, a.size(), b, 0, b.size(), edits);
    return edits;
}

void MyersDiff::compute_recursive(const std::vector<std::string>& a, size_t a_off, size_t N,
                                  const std::vector<std::string>& b, size_t b_off, size_t M,
                                  std::vector<EditItem>& edits) {
    // Strip common prefix
    size_t prefix = 0;
    while (prefix < N && prefix < M && a[a_off + prefix] == b[b_off + prefix]) {
        edits.push_back({EditType::Keep, a_off + prefix, b_off + prefix});
        ++prefix;
    }
    a_off += prefix;
    b_off += prefix;
    N -= prefix;
    M -= prefix;

    // Strip common suffix
    size_t suffix = 0;
    while (suffix < N && suffix < M && a[a_off + N - 1 - suffix] == b[b_off + M - 1 - suffix]) {
        ++suffix;
    }
    N -= suffix;
    M -= suffix;

    if (N == 0 && M == 0) {
        // Only suffix remains
    } else if (N == 0) {
        for (size_t j = 0; j < M; ++j) {
            edits.push_back({EditType::Insert, a_off, b_off + j});
        }
    } else if (M == 0) {
        for (size_t i = 0; i < N; ++i) {
            edits.push_back({EditType::Delete, a_off + i, b_off});
        }
    } else {
        // Linear-space Myers middle snake (Hirschberg's divide-and-conquer)
        const ptrdiff_t n = static_cast<ptrdiff_t>(N);
        const ptrdiff_t m = static_cast<ptrdiff_t>(M);
        const ptrdiff_t max_d = (n + m + 1) / 2;
        const ptrdiff_t delta = n - m;
        const bool odd = (delta & 1) != 0;
        const ptrdiff_t v_offset = n + m;
        const size_t v_size = static_cast<size_t>(2 * v_offset + 1);

        std::vector<ptrdiff_t> vf(v_size, 0);
        std::vector<ptrdiff_t> vb(v_size, 0);

        ptrdiff_t best_x1 = 0, best_y1 = 0, best_x2 = 0, best_y2 = 0;
        bool found = false;

        for (ptrdiff_t d = 0; d <= max_d && !found; ++d) {
            // Forward search
            for (ptrdiff_t k = -d; k <= d; k += 2) {
                ptrdiff_t x1;
                if (k == -d || (k != d && vf[v_offset + k - 1] < vf[v_offset + k + 1])) {
                    x1 = vf[v_offset + k + 1];
                } else {
                    x1 = vf[v_offset + k - 1] + 1;
                }
                ptrdiff_t y1 = x1 - k;
                ptrdiff_t x2 = x1;
                ptrdiff_t y2 = y1;
                while (x2 < n && y2 < m && a[a_off + static_cast<size_t>(x2)] == b[b_off + static_cast<size_t>(y2)]) {
                    ++x2;
                    ++y2;
                }
                vf[v_offset + k] = x2;

                if (odd && (k - delta) >= -(d - 1) && (k - delta) <= (d - 1)) {
                    ptrdiff_t rev_k = k - delta;
                    ptrdiff_t rev_x = n - vb[v_offset + rev_k];
                    if (x2 >= rev_x) {
                        best_x1 = x1;
                        best_y1 = y1;
                        best_x2 = x2;
                        best_y2 = y2;
                        found = true;
                        break;
                    }
                }
            }

            if (found) break;

            // Backward search
            for (ptrdiff_t k = -d; k <= d; k += 2) {
                ptrdiff_t x1;
                if (k == -d || (k != d && vb[v_offset + k - 1] < vb[v_offset + k + 1])) {
                    x1 = vb[v_offset + k + 1];
                } else {
                    x1 = vb[v_offset + k - 1] + 1;
                }
                ptrdiff_t y1 = x1 - k;
                ptrdiff_t x2 = x1;
                ptrdiff_t y2 = y1;
                while (x2 < n && y2 < m &&
                       a[a_off + static_cast<size_t>(n - 1 - x2)] == b[b_off + static_cast<size_t>(m - 1 - y2)]) {
                    ++x2;
                    ++y2;
                }
                vb[v_offset + k] = x2;

                if (!odd && (k - delta) >= -d && (k - delta) <= d) {
                    ptrdiff_t fwd_k = -(k - delta);
                    if (vf[v_offset + fwd_k] >= n - x2) {
                        best_x1 = n - x2;
                        best_y1 = m - y2;
                        best_x2 = n - x1;
                        best_y2 = m - y1;
                        found = true;
                        break;
                    }
                }
            }
        }

        compute_recursive(a, a_off, static_cast<size_t>(best_x1),
                          b, b_off, static_cast<size_t>(best_y1), edits);
        for (ptrdiff_t i = 0; i < best_x2 - best_x1; ++i) {
            edits.push_back({EditType::Keep,
                             a_off + static_cast<size_t>(best_x1 + i),
                             b_off + static_cast<size_t>(best_y1 + i)});
        }
        compute_recursive(a, a_off + static_cast<size_t>(best_x2), N - static_cast<size_t>(best_x2),
                          b, b_off + static_cast<size_t>(best_y2), M - static_cast<size_t>(best_y2), edits);
    }

    for (size_t s = 0; s < suffix; ++s) {
        edits.push_back({EditType::Keep, a_off + N + s, b_off + M + s});
    }
}

} // namespace DiffUtil
