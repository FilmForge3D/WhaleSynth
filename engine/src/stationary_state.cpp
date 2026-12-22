// Stationary state covariance (discrete Lyapunov equation of a 2-state system) and Gaussian draw.
#include <whale_engine/stationary_state.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace whale_engine {

namespace {

constexpr int UNKNOWNS = 3;

// Solves M x = r in place for 3 unknowns (Gaussian elimination, partial pivoting).
std::array<double, UNKNOWNS> _solve(std::array<std::array<double, UNKNOWNS>, UNKNOWNS> matrix,
                                    std::array<double, UNKNOWNS> rhs) {
    for (int column = 0; column < UNKNOWNS; ++column) {
        int pivot = column;
        for (int row = column + 1; row < UNKNOWNS; ++row) {
            if (std::abs(matrix[row][column]) > std::abs(matrix[pivot][column])) pivot = row;
        }
        std::swap(matrix[column], matrix[pivot]);
        std::swap(rhs[column], rhs[pivot]);
        for (int row = column + 1; row < UNKNOWNS; ++row) {
            const double factor = matrix[row][column] / matrix[column][column];
            for (int index = column; index < UNKNOWNS; ++index) matrix[row][index] -= factor * matrix[column][index];
            rhs[row] -= factor * rhs[column];
        }
    }
    std::array<double, UNKNOWNS> solution{};
    for (int row = UNKNOWNS - 1; row >= 0; --row) {
        double value = rhs[row];
        for (int index = row + 1; index < UNKNOWNS; ++index) value -= matrix[row][index] * solution[index];
        solution[row] = value / matrix[row][row];
    }
    return solution;
}

}  // namespace

StateCovariance stationary_covariance(const std::array<double, 4>& a, const std::array<double, 2>& b) {
    const double a11 = a[0];
    const double a12 = a[1];
    const double a21 = a[2];
    const double a22 = a[3];
    // Sigma = A Sigma A^T + b b^T, unknowns (S11, S12, S22).
    const std::array<std::array<double, UNKNOWNS>, UNKNOWNS> matrix{{
        {1.0 - a11 * a11, -2.0 * a11 * a12, -a12 * a12},
        {-a11 * a21, 1.0 - a11 * a22 - a12 * a21, -a12 * a22},
        {-a21 * a21, -2.0 * a21 * a22, 1.0 - a22 * a22},
    }};
    const auto solution = _solve(matrix, {b[0] * b[0], b[0] * b[1], b[1] * b[1]});
    return {solution[0], solution[1], solution[2]};
}

StatePair draw_state(const StateCovariance& covariance, double scale, Random& random) {
    const double first_deviation = std::sqrt(std::max(covariance.first_first, 0.0));
    const double loading = first_deviation > 0.0 ? covariance.first_second / first_deviation : 0.0;
    const double rest = std::sqrt(std::max(covariance.second_second - loading * loading, 0.0));
    const double u = random.normal(0.0, 1.0);
    const double v = random.normal(0.0, 1.0);
    return {scale * first_deviation * u, scale * (loading * u + rest * v)};
}

}  // namespace whale_engine
