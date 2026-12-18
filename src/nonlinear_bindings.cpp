// Copyright (C) 2026 Mathieu Dutour Sikiric <mathieu.dutour@gmail.com>
//
// WebAssembly bindings (Emscripten / embind) of Nonlinear_matrix_computation:
// the nonlinear spectrum and the s-numbers of a matrix acting on l^1, the
// nonlinear spectrum of a matrix l^inf -> l^1 (src_l1spectrum), and the
// Pareto spectrum (src_pareto).
//
// JS API (after loading the module):
//   const m = await createNonlinearModule();
//   const s = JSON.parse(m.paretoSpectrum(n, ["8", "-1", "3", "4"], "exact"));
//   const t = JSON.parse(m.l1Spectrum(rows, cols, entries));
//   const u = JSON.parse(m.l1SNumbers(rows, cols, entries, "slp"));
//   const w = JSON.parse(m.linf1Spectrum(rows, cols, entries));
//
// Matrix entries are strings in row-major order: integers or rationals p/q.
// Each function returns a JSON string. On an error the object has a single
// field "error" with a description.

// clang-format off
// The WASM-safe arithmetic: boost cpp_rational, header-only, no native GMP.
#include "NumberTheoryBoostCppInt.h"
#include "NumberTheoryCommon.h"
#include "MAT_Matrix.h"
#include "Pareto_Spectrum.h"
#include "L1Spec_InfToOne.h"
#include "L1Spec_SNumbers.h"
// clang-format on

#include <emscripten/bind.h>
#include <emscripten/val.h>
#include <cmath>
#include <iomanip>
#include <limits>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using cpp_rational = boost::multiprecision::cpp_rational;
using cpp_int = boost::multiprecision::cpp_int;
using T = cpp_rational;

namespace {

// A stream that discards everything: the libraries log to it.
struct NullBuffer : std::streambuf {
  int overflow(int c) override { return c; }
};
NullBuffer null_buffer;
std::ostream null_stream(&null_buffer);

cpp_rational parse_rational(std::string s) {
  s.erase(std::remove_if(s.begin(), s.end(),
                         [](unsigned char c) { return std::isspace(c); }),
          s.end());
  if (s.empty())
    throw std::runtime_error("empty entry");
  auto parse_int = [](std::string const &t) -> cpp_int {
    size_t i = (t[0] == '-' || t[0] == '+') ? 1 : 0;
    if (i == t.size())
      throw std::runtime_error("invalid entry: " + t);
    for (size_t j = i; j < t.size(); j++)
      if (!std::isdigit(static_cast<unsigned char>(t[j])))
        throw std::runtime_error("invalid entry: " + t);
    return cpp_int(t[0] == '+' ? t.substr(1) : t);
  };
  size_t pos = s.find('/');
  if (pos == std::string::npos)
    return cpp_rational(parse_int(s));
  cpp_int num = parse_int(s.substr(0, pos));
  cpp_int den = parse_int(s.substr(pos + 1));
  if (den == 0)
    throw std::runtime_error("zero denominator: " + s);
  return cpp_rational(num, den);
}

MyMatrix<T> read_matrix(int rows, int cols, emscripten::val const &entries_val) {
  // The entries come as a plain JS array of strings.
  std::vector<std::string> entries =
      emscripten::vecFromJSArray<std::string>(entries_val);
  if (rows < 1 || cols < 1)
    throw std::runtime_error("the dimensions should be positive");
  if (entries.size() != static_cast<size_t>(rows) * static_cast<size_t>(cols))
    throw std::runtime_error("expected " + std::to_string(rows * cols) +
                             " entries, got " +
                             std::to_string(entries.size()));
  MyMatrix<T> A(rows, cols);
  for (int i = 0; i < rows; i++)
    for (int j = 0; j < cols; j++)
      A(i, j) = parse_rational(entries[i * cols + j]);
  return A;
}

// JSON helpers.
std::string jstr(std::string const &s) {
  std::string out = "\"";
  for (char c : s) {
    switch (c) {
    case '"':
      out += "\\\"";
      break;
    case '\\':
      out += "\\\\";
      break;
    case '\n':
      out += "\\n";
      break;
    default:
      out += c;
    }
  }
  return out + "\"";
}

template <typename U> std::string jval(U const &x) {
  std::ostringstream os;
  os << x;
  return jstr(os.str());
}

std::string jdouble(double x) {
  if (!std::isfinite(x))
    return "null";
  std::ostringstream os;
  os << std::setprecision(15) << x;
  return os.str();
}

std::string jbool(bool b) { return b ? "true" : "false"; }

std::string jset(std::vector<int> const &J) {
  std::string out = "[";
  for (size_t i = 0; i < J.size(); i++) {
    if (i > 0)
      out += ",";
    out += std::to_string(J[i] + 1);
  }
  return out + "]";
}

template <typename U> std::string jvec(MyVector<U> const &v) {
  std::string out = "[";
  for (int i = 0; i < v.size(); i++) {
    if (i > 0)
      out += ",";
    out += jval(v(i));
  }
  return out + "]";
}

std::string jerror(std::string const &msg) {
  return "{\"error\":" + jstr(msg) + "}";
}

template <typename F> std::string guarded(F f) {
  try {
    return f();
  } catch (TerminalException const &e) {
    return jerror("the computation failed (TerminalException " +
                  std::to_string(e.eVal) + ")");
  } catch (std::exception const &e) {
    return jerror(e.what());
  } catch (...) {
    return jerror("unknown error");
  }
}

//
// The Pareto spectrum
//

std::string pareto_algebraic(ParetoAlgebraic<T> const &lambda) {
  std::string out = "\"rational\":" + jbool(lambda.is_exact());
  if (lambda.is_exact())
    out += ",\"value\":" + jval(*lambda.rational);
  else
    out += ",\"poly\":" + jstr(ParetoPolyString(lambda.f)) +
           ",\"interval\":[" + jval(lambda.a) + "," + jval(lambda.b) + "]";
  return out;
}

std::string pareto_spectrum_json(ParetoSpectrum<T> const &spec) {
  std::string out = "{\"n\":" + std::to_string(spec.n) +
                    ",\"nSupports\":" + std::to_string(spec.n_supports) +
                    ",\"nProductions\":" + std::to_string(spec.n_productions) +
                    ",\"eigenvalues\":[";
  bool first = true;
  for (auto const &e : spec.eigenvalues) {
    if (!first)
      out += ",";
    first = false;
    out += "{\"approx\":" + jdouble(e.approx) +
           ",\"certified\":" + jbool(e.certified) + "," +
           pareto_algebraic(e.lambda) + ",\"supports\":[";
    for (size_t s = 0; s < e.supports.size(); s++)
      out += (s > 0 ? "," : "") + jset(e.supports[s]);
    out += "],\"undecided\":[";
    for (size_t s = 0; s < e.undecided.size(); s++)
      out += (s > 0 ? "," : "") + jset(e.undecided[s]);
    out += "]";
    if (e.x_exact)
      out += ",\"x\":" + jvec(*e.x_exact);
    out += "}";
  }
  return out + "]}";
}

std::string paretoSpectrum(int n, emscripten::val const &entries,
                           std::string const &mode) {
  return guarded([&]() -> std::string {
    MyMatrix<T> A = read_matrix(n, n, entries);
    if (mode == "exact") {
      if (n > 16)
        throw std::runtime_error("the exact mode is limited to n <= 16");
      return pareto_spectrum_json(ParetoSpectrumExact(A, null_stream));
    }
    if (mode == "certify") {
      if (n > 18)
        throw std::runtime_error("the certify mode is limited to n <= 18");
      return pareto_spectrum_json(ParetoSpectrumCertify(A, null_stream));
    }
    if (mode == "float") {
      if (n > 20)
        throw std::runtime_error("the float mode is limited to n <= 20");
      MyMatrix<double> Ad = UniversalMatrixConversion<double, T>(A);
      std::vector<ParetoFloatEigen> list = ParetoSpectrumFloat(Ad, 1e-10);
      std::string out = "{\"n\":" + std::to_string(n) + ",\"eigenvalues\":[";
      for (size_t i = 0; i < list.size(); i++) {
        if (i > 0)
          out += ",";
        out += "{\"approx\":" + jdouble(list[i].lambda) +
               ",\"support\":" + jset(list[i].J) +
               ",\"nSupports\":" + std::to_string(list[i].n_supports) + "}";
      }
      return out + "]}";
    }
    if (mode == "sample") {
      if (n > 200)
        throw std::runtime_error("the sample mode is limited to n <= 200");
      std::mt19937 rng(1);
      std::vector<ParetoSampled<T>> list =
          ParetoSample(A, 20 * n, 100000, true, rng, null_stream);
      std::string out = "{\"n\":" + std::to_string(n) + ",\"eigenvalues\":[";
      for (size_t i = 0; i < list.size(); i++) {
        auto const &s = list[i];
        if (i > 0)
          out += ",";
        out += "{\"approx\":" + jdouble(s.lambda_float) +
               ",\"support\":" + jset(s.J) +
               ",\"nStarts\":" + std::to_string(s.n_starts) +
               ",\"certified\":" + jbool(s.cert.has_value());
        if (s.cert)
          out += "," + pareto_algebraic(s.cert->lambda);
        out += "}";
      }
      return out + "]}";
    }
    throw std::runtime_error("unknown mode: " + mode);
  });
}

//
// The nonlinear spectrum on l^1
//

std::string spectrum_json(int rows, int cols, T const &norm,
                          L1NonlinearSpectrum<T> const &spec) {
  std::string out = "{\"rows\":" + std::to_string(rows) +
                    ",\"cols\":" + std::to_string(cols) +
                    ",\"norm\":" + jval(norm) +
                    ",\"nRays\":" + std::to_string(spec.n_rays) +
                    ",\"eigenvalues\":[";
  for (size_t i = 0; i < spec.eigenvalues.size(); i++) {
    auto const &e = spec.eigenvalues[i];
    if (i > 0)
      out += ",";
    out += "{\"value\":" + jval(e.lambda) + ",\"approx\":" +
           jdouble(UniversalScalarConversion<double, T>(e.lambda)) +
           ",\"nRays\":" + std::to_string(e.rays.size());
    if (!e.rays.empty()) {
      auto const &r = e.rays.front();
      out += ",\"x\":" + jvec(r.x) + ",\"u\":" + jvec(r.cert.u) +
             ",\"v\":" + jvec(r.cert.v);
    }
    out += "}";
  }
  return out + "]}";
}

std::string l1Spectrum(int rows, int cols,
                       emscripten::val const &entries) {
  return guarded([&]() -> std::string {
    MyMatrix<T> A = read_matrix(rows, cols, entries);
    if (cols > 9 || rows > 12)
      throw std::runtime_error(
          "the exact spectrum is limited to n <= 9 columns and m <= 12 rows");
    L1NonlinearSpectrum<T> spec = ComputeL1NonlinearSpectrum(A, null_stream);
    return spectrum_json(rows, cols, L1OperatorNorm(A), spec);
  });
}

//
// The nonlinear spectrum of l^inf -> l^1: the critical values of
// ||A x||_1 / ||x||_inf. The largest one is ||A||_{inf->1}.
//

std::string linf1Spectrum(int rows, int cols,
                          emscripten::val const &entries) {
  return guarded([&]() -> std::string {
    MyMatrix<T> A = read_matrix(rows, cols, entries);
    if (cols > 7 || rows > 12)
      throw std::runtime_error(
          "the exact spectrum is limited to n <= 7 columns and m <= 12 rows");
    L1NonlinearSpectrum<T> spec =
        ComputeInfOneNonlinearSpectrum(A, null_stream);
    T norm = spec.eigenvalues.empty() ? T(0) : spec.eigenvalues.front().lambda;
    return spectrum_json(rows, cols, norm, spec);
  });
}

std::string l1SNumbers(int rows, int cols,
                       emscripten::val const &entries,
                       std::string const &method) {
  return guarded([&]() -> std::string {
    MyMatrix<T> A = read_matrix(rows, cols, entries);
    if (cols > 10 || rows > 12)
      throw std::runtime_error(
          "the s-numbers are limited to n <= 10 columns and m <= 12 rows");
    L1SNumberOptions<T> opts;
    opts.certify = true;
    if (method == "slp")
      opts.use_slp = true;
    else if (method == "es")
      opts.use_slp = false;
    else
      throw std::runtime_error("unknown method: " + method);
    std::vector<L1SNumberResult<T>> list =
        ComputeL1SNumbers(A, opts, null_stream);
    std::string out = "{\"rows\":" + std::to_string(rows) +
                      ",\"cols\":" + std::to_string(cols) + ",\"snumbers\":[";
    for (size_t i = 0; i < list.size(); i++) {
      auto const &r = list[i];
      if (i > 0)
        out += ",";
      out += "{\"k\":" + std::to_string(r.k) + ",\"exact\":" +
             jbool(r.exact) + ",\"certified\":" + jbool(r.certified) +
             ",\"sigmaLower\":" + jdouble(r.sigma_lower) +
             ",\"sigmaUpper\":" + jdouble(r.sigma_upper) +
             ",\"estB\":" + jdouble(r.est_b) + ",\"estC\":" +
             jdouble(r.est_c) + ",\"estA\":" + jdouble(r.est_a) +
             ",\"estDual\":" + jdouble(r.est_dual) +
             ",\"statB\":" + jbool(r.stat_b) + ",\"statC\":" +
             jbool(r.stat_c) + ",\"statA\":" + jbool(r.stat_a);
      if (r.certified || r.exact) {
        auto both = [](T const &v) -> std::string {
          return "{\"exact\":" + jval(v) + ",\"approx\":" +
                 jdouble(UniversalScalarConversion<double, T>(v)) + "}";
        };
        out += ",\"lowerB\":" + both(r.lower_b) + ",\"lowerC\":" +
               both(r.lower_c) + ",\"upperC\":" + both(r.upper_c) +
               ",\"upperA\":" + both(r.upper_a);
      }
      out += "}";
    }
    return out + "]}";
  });
}

} // namespace

EMSCRIPTEN_BINDINGS(nonlinear_module) {
  emscripten::function("paretoSpectrum", &paretoSpectrum);
  emscripten::function("l1Spectrum", &l1Spectrum);
  emscripten::function("l1SNumbers", &l1SNumbers);
  emscripten::function("linf1Spectrum", &linf1Spectrum);
}
