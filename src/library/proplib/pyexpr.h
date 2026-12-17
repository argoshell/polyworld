/*
 * Portions Copyright (c) 1999-2003 Apple Computer, Inc. All Rights
 * Reserved.
 *
 * This file contains Original Code and/or Modifications of Original Code
 * as defined in and that are subject to the Apple Public Source License
 * Version 2.0 (the 'License'). You may not use this file except in
 * compliance with the License. Please obtain a copy of the License at
 * http://www.opensource.apple.com/apsl/ and read it before using this
 * file.
 *
 * The Original Code and all software distributed under the License are
 * distributed on an 'AS IS' basis, WITHOUT WARRANTY OF ANY KIND, EITHER
 * EXPRESS OR IMPLIED, AND APPLE HEREBY DISCLAIMS ALL SUCH WARRANTIES,
 * INCLUDING WITHOUT LIMITATION, ANY WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE, QUIET ENJOYMENT OR NON-INFRINGEMENT.
 * Please see the License for the specific language governing rights and
 * limitations under the License.
 *
 * Added 2026-12-17 by the Polyworld WebAssembly port
 * (https://github.com/argoshell/polyworld, branch wasm):
 * Python-subset expression evaluator for worldfiles (see pyexpr.cc).
 */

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
