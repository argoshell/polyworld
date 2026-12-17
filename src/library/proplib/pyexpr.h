#pragma once

#include <string>

namespace proplib
{
	// Evaluates the Python expression subset that worldfile/schema expressions
	// use, once proplib has substituted property references with literal values:
	//
	//   literals    123  1.5  1e-3  "str"  'str'  True  False  None
	//   arithmetic  + - * / // % **  (unary + -)
	//   comparison  == != < <= > >=  (chained, as in Python)
	//   logic       and  or  not     (Python semantics: and/or yield an operand)
	//   other       x if cond else y    ( )    min() max() abs() int() float() bool() str() round()
	//
	// On success returns true and stores Python's str() of the result in
	// `result`; on failure returns false and stores an error message.
	//
	// This replaces the external `python` process (interpreter.py) on
	// platforms that cannot spawn processes, such as WebAssembly.
	bool PyExprEval( const std::string &expr, std::string &result );
}
