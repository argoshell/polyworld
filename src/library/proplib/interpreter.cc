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
 * Modified 2026-12-17 by the Polyworld WebAssembly port
 * (https://github.com/argoshell/polyworld, branch wasm):
 * Under __EMSCRIPTEN__, evaluates worldfile expressions with the built-in
 * evaluator in pyexpr.cc instead of a Python subprocess.
 */

#include "interpreter.h"

#include <assert.h>
#include <stdio.h>
#include <unistd.h>

#include <sstream>

#include "dom.h"
#include "pyexpr.h"
#include "parser.h"
#include "utils/misc.h"
#include "utils/Resources.h"

using namespace std;
using namespace proplib;

// ----------------------------------------------------------------------
// ----------------------------------------------------------------------
// --- CLASS ExpressionEvaluator
// ----------------------------------------------------------------------
// ----------------------------------------------------------------------
Interpreter::ExpressionEvaluator::ExpressionEvaluator( Expression *expr )
: _expr( expr )
, _isEvaluating( false )
{
}

Interpreter::ExpressionEvaluator::~ExpressionEvaluator()
{
}

Expression *Interpreter::ExpressionEvaluator::getExpression()
{
	return _expr;
}

string Interpreter::ExpressionEvaluator::evaluate( Property *prop )
{
	if( _isEvaluating )
		prop->err( "Dependency cycle" );

	_isEvaluating = true;

	// ---
	// --- Generate Python Code
	// ---
	stringstream exprbuf;

	itfor( list<ExpressionElement *>, _expr->elements, it )
	{
		switch( (*it)->type )
		{
		case ExpressionElement::Misc:
			{
				MiscExpressionElement *element = dynamic_cast<MiscExpressionElement *>( *it );

				// Add leading whitespace if not first element.
				if( it != _expr->elements.begin() )
					exprbuf << element->token->getDecorationString();

				// Don't add trailing semicolon
				if( (element != _expr->elements.back()) || (element->token->type != Token::Semicolon) )
					exprbuf << element->token->text;
			}
			break;
		case ExpressionElement::Symbol:
			{
				SymbolExpressionElement *element = dynamic_cast<SymbolExpressionElement *>( *it );
				SymbolPath *symbolPath = element->symbolPath;
				
				// Add leading whitespace if not first element.
				if( it != _expr->elements.begin() )
					exprbuf << symbolPath->head->token->getDecorationString();
				
				Symbol sym;
				if( prop->findSymbol(symbolPath, sym) )
				{
					switch( sym.type )
					{
					case Symbol::EnumValue:
					case Symbol::Class:
						exprbuf << '"' << symbolPath->tail->getText() << '"';
						break;
					case Symbol::Property:
						{
							if( sym.prop->getType() != Node::Scalar )
								prop->err( string("Illegal reference to non-scalar ") + symbolPath->toString() + "." );

							if( sym.prop->getSubtype() == Node::Runtime )
								prop->err( string("Illegal reference to runtime property ") + symbolPath->toString() + ". Only dynamic expresssions may use runtime properties." );

							string value = (string)*sym.prop;
							if( sym.prop->isEnumValue(value) || sym.prop->isString() )
								exprbuf << '"' << value << '"';
							else
								exprbuf << value;
						}
						break;
					default:
						PANIC();
					}
				}
				else
				{
					// Hopefully a Python symbol.
					exprbuf << symbolPath->toString();
				}
			}
			break;
		default:
			PANIC();
		}
	}

	// ---
	// --- Execute Python Code
	// ---
	char result[1024 * 4];

	//cout << exprbuf.str() << endl;

	bool success = Interpreter::eval( exprbuf.str(), result, sizeof(result) );
	if( !success )
	{
		prop->err( string("[Python] ") + result );
	}

	_isEvaluating = false;

	return result;
}


// ----------------------------------------------------------------------
// ----------------------------------------------------------------------
// --- CLASS InterpreterProcess
// ----------------------------------------------------------------------
// ----------------------------------------------------------------------
#ifndef __EMSCRIPTEN__
class InterpreterProcess {
    int const PIPE_READ = 0;
    int const PIPE_WRITE = 1;

    int stdinPipe[2];
    int stdoutPipe[2];

    ssize_t write(void const *buf, size_t n) {
        return ::write(stdinPipe[PIPE_WRITE], buf, n);
    }

    ssize_t read(void *buf, size_t n) {
        return ::read(stdoutPipe[PIPE_READ], buf, n);
    }

    void createPythonProcess() {
        REQUIRE( 0 == pipe(stdinPipe) );
        REQUIRE( 0 == pipe(stdoutPipe) );

        string script_path = Resources::getInterpreterScript();

        if(0 == fork()) {
            // child process

            // redirect stdin
            REQUIRE( -1 != dup2(stdinPipe[PIPE_READ], STDIN_FILENO) );
            // redirect stdout
            REQUIRE( -1 != dup2(stdoutPipe[PIPE_WRITE], STDOUT_FILENO) );

            // run child process image
            execlp("python", "python", script_path.c_str(), NULL);
            PANIC();
        }
    }

    void closePipes() {
        close(stdinPipe[PIPE_READ]);
        close(stdinPipe[PIPE_WRITE]);
        close(stdoutPipe[PIPE_READ]);
        close(stdoutPipe[PIPE_WRITE]);
    }

public:
    InterpreterProcess() {
        createPythonProcess();
    }

    ~InterpreterProcess() {
        write("exit\n", 5);
        closePipes();
    }

    bool eval(const std::string &expr,
              char *result, size_t result_size) {
        
        char writebuf[1024*8];
        sprintf(writebuf, "<expr>\n%s\n</expr>\n", expr.c_str());
        size_t writelen = strlen(writebuf);
        REQUIRE( ssize_t(writelen) == write(writebuf, writelen) );

        char success;
        REQUIRE( 1 == read(&success, 1) );
        REQUIRE( success == 'S' || success == 'F' );
        
        char readlen_str[11];
        REQUIRE( 10 == read(readlen_str, 10) );
        readlen_str[10] = '\0';
        size_t readlen = (size_t)atoi(readlen_str);
        
        REQUIRE( readlen < result_size );
        REQUIRE( ssize_t(readlen) == read(result, readlen) );
        result[readlen] = '\0';

        return success == 'S';
    }
};

#endif // __EMSCRIPTEN__

// ----------------------------------------------------------------------
// ----------------------------------------------------------------------
// --- CLASS Interpreter
// ----------------------------------------------------------------------
// ----------------------------------------------------------------------

#ifdef __EMSCRIPTEN__
// No subprocesses in WebAssembly: evaluate with the built-in Python-subset
// evaluator instead of an external python process.
InterpreterProcess *Interpreter::process = nullptr;

void Interpreter::init() {}
void Interpreter::dispose() {}

bool Interpreter::eval( const std::string &expr,
						char *result, size_t result_size )
{
	string out;
	bool ok = PyExprEval( expr, out );
	REQUIRE( out.size() < result_size );
	strcpy( result, out.c_str() );
	return ok;
}
#else
InterpreterProcess *Interpreter::process = nullptr;

void Interpreter::init()
{
	REQUIRE( !process );
    process = new InterpreterProcess();
}

void Interpreter::dispose()
{
	REQUIRE( process );
    delete process;
    process = nullptr;
}

bool Interpreter::eval( const std::string &expr,
						char *result, size_t result_size )
{
    return process->eval(expr, result, result_size);
}
#endif // __EMSCRIPTEN__
