#pragma once

#include <string>

bool evaluateExpression(const std::wstring& expression, double& result, std::wstring& error);
std::wstring formatCalculatorResult(double value);
