#pragma once

// Freestanding double-precision math runtime for CrossPoint SD-card apps.
// Implemented in sdk/runtime/cp_app_math.c and covered by host comparisons
// against the system libm.

#ifdef __cplusplus
extern "C" {
#endif

double fabs(double x);
float fabsf(float x);
double floor(double x);
double ceil(double x);
double trunc(double x);
double round(double x);
long lround(double x);
long long llround(double x);
double fmod(double x, double y);
double sqrt(double x);
double cbrt(double x);
double pow(double x, double y);
double exp(double x);
double log(double x);
double log10(double x);
double log2(double x);
double sin(double x);
double cos(double x);
double tan(double x);
double asin(double x);
double acos(double x);
double atan(double x);
double atan2(double y, double x);
double sinh(double x);
double cosh(double x);
double tanh(double x);
double asinh(double x);
double acosh(double x);
double atanh(double x);
double hypot(double x, double y);
double fmax(double x, double y);
double fmin(double x, double y);
double frexp(double x, int* exponent);
double ldexp(double x, int exponent);
double erf(double x);
double erfc(double x);
double lgamma(double x);
double tgamma(double x);

#ifdef __cplusplus
}
#endif
