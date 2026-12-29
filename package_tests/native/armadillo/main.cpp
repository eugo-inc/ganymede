/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for armadillo: core API; calls arma::solve(), arma::norm(), fit(), arma::det().
 */

#include <armadillo>

#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>

int main() {
    // A x = b with x = (1, -2, 3) by construction.
    const arma::mat a = {{4.0, -2.0, 1.0}, {-2.0, 4.0, -2.0}, {1.0, -2.0, 4.0}};
    const arma::vec want = {1.0, -2.0, 3.0};
    const arma::vec b = a * want;
    const arma::vec x = arma::solve(a, b);
    const arma::vec t = {0.0, 1.0, 2.0, 3.0, 4.0};
    arma::mat design(5, 2);
    design.col(0).ones();
    design.col(1) = t;
    const arma::vec y = 2.0 + 0.5 * t;
    const arma::vec fit = arma::solve(design, y);
    const double solve_err = arma::norm(x - want, "inf");
    const double fit_err = std::fabs(fit(0) - 2.0) + std::fabs(fit(1) - 0.5);
    const double det_err = std::fabs(arma::det(a) - 36.0);
    std::printf("ARMADILLO-CHECK: solve err %.3e, least-squares err %.3e, det err %.3e (version %s)\n", solve_err, fit_err,
                det_err, arma::arma_version::as_string().c_str());

    // 900 unknowns, at most five numbers in a row, not symmetric.
    const arma::uword k = 30, n = k * k;
    arma::sp_mat sparse(n, n);
    for (arma::uword i = 0; i < n; ++i) {
        sparse(i, i) = 4.0;
        if (i % k != 0) sparse(i, i - 1) = -1.3;
        if (i % k != k - 1) sparse(i, i + 1) = -0.7;
        if (i >= k) sparse(i, i - k) = -1.0;
        if (i + k < n) sparse(i, i + k) = -1.0;
    }
    const arma::vec right(n, arma::fill::ones);
    const arma::vec dense_x = arma::solve(arma::mat(sparse), right);
    arma::vec sparse_x;
    const bool is_solved = arma::spsolve(sparse_x, sparse, right);
    const double sparse_err = is_solved ? arma::norm(sparse_x - dense_x, "inf") / arma::norm(dense_x, "inf") : 1.0;

    arma::sp_mat hopeless(4, 4);
    hopeless(3, 0) = hopeless(3, 1) = hopeless(3, 3) = 1.0;
    const arma::vec ones(4, arma::fill::ones);
    arma::vec none;
    const bool is_hopeless_solved = arma::spsolve(none, hopeless, ones);
    std::string message;
    try {
        none = arma::spsolve(hopeless, ones);
    } catch (const std::runtime_error& error) {
        message = error.what();
    }
    std::printf("ARMADILLO-CHECK: sparse err %.3e, no solution: %s, \"%s\"\n", sparse_err,
                is_hopeless_solved ? "true" : "false", message.c_str());

    if (solve_err > 1e-12 || fit_err > 1e-12 || det_err > 1e-10 || sparse_err > 1e-10 || is_hopeless_solved ||
        message != "spsolve(): solution not found") {
        std::printf("ARMADILLO-CHECK: FAIL\n");
        return 1;
    }
    std::printf("ARMADILLO-CHECK: PASS\n");
    return 0;
}
