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
 * Python-subset expression evaluator for worldfiles, used by the
 * WebAssembly build in place of a Python subprocess.
 */

#include "pyexpr.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <memory>
#include <stdexcept>
#include <vector>

using namespace std;

namespace
{
	// ----------------------------------------------------------------------
	// --- Values
	// ----------------------------------------------------------------------
	struct Val
	{
		enum Type { NONE, BOOL, INT, FLOAT, STR } t = NONE;
		long long i = 0;   // BOOL and INT
		double f = 0;      // FLOAT
		string s;          // STR

		static Val none() { return Val(); }
		static Val boolean( bool b ) { Val v; v.t = BOOL; v.i = b ? 1 : 0; return v; }
		static Val integer( long long i ) { Val v; v.t = INT; v.i = i; return v; }
		static Val real( double f ) { Val v; v.t = FLOAT; v.f = f; return v; }
		static Val str( const string &s ) { Val v; v.t = STR; v.s = s; return v; }

		bool isNum() const { return t == BOOL || t == INT || t == FLOAT; }
		bool isIntLike() const { return t == BOOL || t == INT; }
		double num() const { return t == FLOAT ? f : (double)i; }
	};

	struct PyError : runtime_error
	{
		PyError( const string &msg ) : runtime_error( msg ) {}
	};

	const char *typeName( const Val &v )
	{
		switch( v.t )
		{
		case Val::NONE: return "NoneType";
		case Val::BOOL: return "bool";
		case Val::INT: return "int";
		case Val::FLOAT: return "float";
		case Val::STR: return "str";
		}
		return "?";
	}

	bool truthy( const Val &v )
	{
		switch( v.t )
		{
		case Val::NONE: return false;
		case Val::BOOL:
		case Val::INT: return v.i != 0;
		case Val::FLOAT: return v.f != 0.0;
		case Val::STR: return !v.s.empty();
		}
		return false;
	}

	// Python's repr()/str() for floats: shortest digits that round-trip,
	// positional for 1e-4 <= |x| < 1e16, otherwise exponent form.
	string floatRepr( double v )
	{
		if( isnan(v) ) return "nan";
		if( isinf(v) ) return v > 0 ? "inf" : "-inf";
		if( v == 0.0 ) return signbit(v) ? "-0.0" : "0.0";

		char buf[64];
		for( int p = 1; p <= 17; p++ )
		{
			snprintf( buf, sizeof(buf), "%.*e", p - 1, v );
			if( strtod(buf, NULL) == v )
				break;
		}

		// buf is like "-1.2345e+05"
		string s = buf;
		bool neg = s[0] == '-';
		if( neg ) s = s.substr( 1 );
		size_t epos = s.find( 'e' );
		int exp = atoi( s.c_str() + epos + 1 );
		string digits;
		for( size_t k = 0; k < epos; k++ )
			if( isdigit((unsigned char)s[k]) )
				digits += s[k];
		while( digits.size() > 1 && digits.back() == '0' )
			digits.pop_back();

		string out;
		if( exp >= -4 && exp < 16 )
		{
			if( exp >= 0 )
			{
				string ip = digits.substr( 0, min((size_t)exp + 1, digits.size()) );
				while( (int)ip.size() < exp + 1 )
					ip += '0';
				string fp = (size_t)exp + 1 < digits.size() ? digits.substr( exp + 1 ) : "0";
				out = ip + "." + fp;
			}
			else
			{
				out = "0." + string( -exp - 1, '0' ) + digits;
			}
		}
		else
		{
			out = digits.substr( 0, 1 );
			if( digits.size() > 1 )
				out += "." + digits.substr( 1 );
			snprintf( buf, sizeof(buf), "e%c%02d", exp < 0 ? '-' : '+', abs(exp) );
			out += buf;
		}

		return neg ? "-" + out : out;
	}

	string toStr( const Val &v )
	{
		switch( v.t )
		{
		case Val::NONE: return "None";
		case Val::BOOL: return v.i ? "True" : "False";
		case Val::INT: return to_string( v.i );
		case Val::FLOAT: return floatRepr( v.f );
		case Val::STR: return v.s;
		}
		return "";
	}

	// ----------------------------------------------------------------------
	// --- Tokenizer
	// ----------------------------------------------------------------------
	struct Tok
	{
		enum Type { END, NUM, STR, NAME, OP } t;
		string text;
		Val val;
	};

	vector<Tok> tokenize( const string &src )
	{
		vector<Tok> toks;
		size_t i = 0, n = src.size();
		static const char *ops[] = { "**", "//", "==", "!=", "<=", ">=",
									 "+", "-", "*", "/", "%", "<", ">", "(", ")", ",", NULL };
		while( i < n )
		{
			char c = src[i];
			if( isspace((unsigned char)c) || c == '\\' ) { i++; continue; }

			if( isdigit((unsigned char)c) || (c == '.' && i + 1 < n && isdigit((unsigned char)src[i+1])) )
			{
				size_t j = i;
				bool isFloat = false;
				while( j < n && (isdigit((unsigned char)src[j]) || src[j] == '_') ) j++;
				if( j < n && src[j] == '.' ) { isFloat = true; j++; while( j < n && isdigit((unsigned char)src[j]) ) j++; }
				if( j < n && (src[j] == 'e' || src[j] == 'E') )
				{
					size_t k = j + 1;
					if( k < n && (src[k] == '+' || src[k] == '-') ) k++;
					if( k < n && isdigit((unsigned char)src[k]) )
					{
						isFloat = true;
						j = k;
						while( j < n && isdigit((unsigned char)src[j]) ) j++;
					}
				}
				string text;
				for( size_t k = i; k < j; k++ ) if( src[k] != '_' ) text += src[k];
				Tok t{ Tok::NUM, text, Val() };
				t.val = isFloat ? Val::real( strtod(text.c_str(), NULL) )
				                : Val::integer( strtoll(text.c_str(), NULL, 10) );
				toks.push_back( t );
				i = j;
				continue;
			}

			if( c == '"' || c == '\'' )
			{
				char q = c;
				string s;
				size_t j = i + 1;
				while( j < n && src[j] != q )
				{
					if( src[j] == '\\' && j + 1 < n )
					{
						char e = src[++j];
						switch( e )
						{
						case 'n': s += '\n'; break;
						case 't': s += '\t'; break;
						default: s += e; break;
						}
					}
					else
						s += src[j];
					j++;
				}
				if( j >= n ) throw PyError( "EOL while scanning string literal" );
				Tok t{ Tok::STR, s, Val::str(s) };
				toks.push_back( t );
				i = j + 1;
				continue;
			}

			if( isalpha((unsigned char)c) || c == '_' )
			{
				size_t j = i;
				while( j < n && (isalnum((unsigned char)src[j]) || src[j] == '_' || src[j] == '.') ) j++;
				toks.push_back( Tok{ Tok::NAME, src.substr(i, j - i), Val() } );
				i = j;
				continue;
			}

			bool matched = false;
			for( const char **op = ops; *op; op++ )
			{
				size_t len = strlen( *op );
				if( src.compare(i, len, *op) == 0 )
				{
					toks.push_back( Tok{ Tok::OP, *op, Val() } );
					i += len;
					matched = true;
					break;
				}
			}
			if( !matched )
				throw PyError( string("invalid syntax at '") + c + "'" );
		}
		toks.push_back( Tok{ Tok::END, "", Val() } );
		return toks;
	}

	// ----------------------------------------------------------------------
	// --- AST
	// ----------------------------------------------------------------------
	struct Node;
	typedef unique_ptr<Node> NodeP;

	struct Node
	{
		enum Kind { LIT, UNARY, BIN, AND, OR, NOT, TERNARY, COMPARE, CALL } kind;
		Val val;                 // LIT
		string op;               // UNARY, BIN, CALL (function name)
		vector<NodeP> kids;      // operands; for COMPARE: operands, ops in cmpOps
		vector<string> cmpOps;
	};

	NodeP mk( Node::Kind k ) { NodeP n( new Node() ); n->kind = k; return n; }

	// ----------------------------------------------------------------------
	// --- Parser (Python precedence)
	// ----------------------------------------------------------------------
	class Parser
	{
	public:
		Parser( const vector<Tok> &toks ) : toks( toks ), pos( 0 ) {}

		NodeP parseAll()
		{
			NodeP n = ternary();
			if( peek().t != Tok::END )
				throw PyError( "invalid syntax near '" + peek().text + "'" );
			return n;
		}

	private:
		const vector<Tok> &toks;
		size_t pos;

		const Tok &peek() { return toks[pos]; }
		bool isOp( const char *op ) { return peek().t == Tok::OP && peek().text == op; }
		bool isKw( const char *kw ) { return peek().t == Tok::NAME && peek().text == kw; }
		void expectOp( const char *op )
		{
			if( !isOp(op) ) throw PyError( string("expected '") + op + "'" );
			pos++;
		}

		NodeP ternary()
		{
			NodeP body = orExpr();
			if( isKw("if") )
			{
				pos++;
				NodeP cond = orExpr();
				if( !isKw("else") ) throw PyError( "expected 'else'" );
				pos++;
				NodeP alt = ternary();
				NodeP n = mk( Node::TERNARY );
				n->kids.push_back( std::move(cond) );
				n->kids.push_back( std::move(body) );
				n->kids.push_back( std::move(alt) );
				return n;
			}
			return body;
		}

		NodeP orExpr()
		{
			NodeP l = andExpr();
			while( isKw("or") )
			{
				pos++;
				NodeP n = mk( Node::OR );
				n->kids.push_back( std::move(l) );
				n->kids.push_back( andExpr() );
				l = std::move( n );
			}
			return l;
		}

		NodeP andExpr()
		{
			NodeP l = notExpr();
			while( isKw("and") )
			{
				pos++;
				NodeP n = mk( Node::AND );
				n->kids.push_back( std::move(l) );
				n->kids.push_back( notExpr() );
				l = std::move( n );
			}
			return l;
		}

		NodeP notExpr()
		{
			if( isKw("not") )
			{
				pos++;
				NodeP n = mk( Node::NOT );
				n->kids.push_back( notExpr() );
				return n;
			}
			return comparison();
		}

		NodeP comparison()
		{
			NodeP first = arith();
			static const char *cmps[] = { "==", "!=", "<=", ">=", "<", ">", NULL };
			NodeP n;
			for( ;; )
			{
				const char *found = NULL;
				for( const char **c = cmps; *c; c++ ) if( isOp(*c) ) { found = *c; break; }
				if( !found ) break;
				pos++;
				if( !n )
				{
					n = mk( Node::COMPARE );
					n->kids.push_back( std::move(first) );
				}
				n->cmpOps.push_back( found );
				n->kids.push_back( arith() );
			}
			return n ? std::move( n ) : std::move( first );
		}

		NodeP arith()
		{
			NodeP l = term();
			while( isOp("+") || isOp("-") )
			{
				NodeP n = mk( Node::BIN );
				n->op = toks[pos++].text;
				n->kids.push_back( std::move(l) );
				n->kids.push_back( term() );
				l = std::move( n );
			}
			return l;
		}

		NodeP term()
		{
			NodeP l = factor();
			while( isOp("*") || isOp("/") || isOp("//") || isOp("%") )
			{
				NodeP n = mk( Node::BIN );
				n->op = toks[pos++].text;
				n->kids.push_back( std::move(l) );
				n->kids.push_back( factor() );
				l = std::move( n );
			}
			return l;
		}

		NodeP factor()
		{
			if( isOp("+") || isOp("-") )
			{
				NodeP n = mk( Node::UNARY );
				n->op = toks[pos++].text;
				n->kids.push_back( factor() );
				return n;
			}
			return power();
		}

		NodeP power()
		{
			NodeP base = atom();
			if( isOp("**") )
			{
				pos++;
				NodeP n = mk( Node::BIN );
				n->op = "**";
				n->kids.push_back( std::move(base) );
				n->kids.push_back( factor() );   // right-assoc, binds unary on the right
				return n;
			}
			return base;
		}

		NodeP atom()
		{
			const Tok &t = peek();
			if( t.t == Tok::NUM || t.t == Tok::STR )
			{
				pos++;
				NodeP n = mk( Node::LIT );
				n->val = t.val;
				// Adjacent string literals concatenate.
				while( t.t == Tok::STR && peek().t == Tok::STR )
					n->val.s += toks[pos++].val.s;
				return n;
			}
			if( isOp("(") )
			{
				pos++;
				NodeP n = ternary();
				expectOp( ")" );
				return n;
			}
			if( t.t == Tok::NAME )
			{
				pos++;
				if( t.text == "True" ) { NodeP n = mk( Node::LIT ); n->val = Val::boolean(true); return n; }
				if( t.text == "False" ) { NodeP n = mk( Node::LIT ); n->val = Val::boolean(false); return n; }
				if( t.text == "None" ) { NodeP n = mk( Node::LIT ); n->val = Val::none(); return n; }
				if( isOp("(") )
				{
					pos++;
					NodeP n = mk( Node::CALL );
					n->op = t.text;
					if( !isOp(")") )
					{
						for( ;; )
						{
							n->kids.push_back( ternary() );
							if( isOp(",") ) { pos++; continue; }
							break;
						}
					}
					expectOp( ")" );
					return n;
				}
				throw PyError( "name '" + t.text + "' is not defined" );
			}
			if( t.t == Tok::END )
				throw PyError( "unexpected EOF while parsing" );
			throw PyError( "invalid syntax near '" + t.text + "'" );
		}
	};

	// ----------------------------------------------------------------------
	// --- Evaluation
	// ----------------------------------------------------------------------
	Val eval( const Node &n );

	long long floorDiv( long long a, long long b )
	{
		long long q = a / b;
		if( (a % b != 0) && ((a < 0) != (b < 0)) ) q--;
		return q;
	}

	Val binary( const string &op, const Val &a, const Val &b )
	{
		if( op == "+" && a.t == Val::STR && b.t == Val::STR )
			return Val::str( a.s + b.s );

		if( !a.isNum() || !b.isNum() )
			throw PyError( "unsupported operand type(s) for " + op + ": '" + typeName(a) + "' and '" + typeName(b) + "'" );

		bool ints = a.isIntLike() && b.isIntLike();

		if( op == "+" ) return ints ? Val::integer( a.i + b.i ) : Val::real( a.num() + b.num() );
		if( op == "-" ) return ints ? Val::integer( a.i - b.i ) : Val::real( a.num() - b.num() );
		if( op == "*" ) return ints ? Val::integer( a.i * b.i ) : Val::real( a.num() * b.num() );
		if( op == "/" )
		{
			if( b.num() == 0 ) throw PyError( "division by zero" );
			return Val::real( a.num() / b.num() );
		}
		if( op == "//" )
		{
			if( b.num() == 0 ) throw PyError( "integer division or modulo by zero" );
			return ints ? Val::integer( floorDiv(a.i, b.i) ) : Val::real( floor(a.num() / b.num()) );
		}
		if( op == "%" )
		{
			if( b.num() == 0 ) throw PyError( "integer division or modulo by zero" );
			if( ints )
			{
				long long r = a.i % b.i;
				if( r != 0 && ((r < 0) != (b.i < 0)) ) r += b.i;
				return Val::integer( r );
			}
			double r = fmod( a.num(), b.num() );
			if( r != 0 && ((r < 0) != (b.num() < 0)) ) r += b.num();
			return Val::real( r );
		}
		if( op == "**" )
		{
			if( ints && b.i >= 0 )
			{
				long long r = 1, base = a.i;
				for( long long e = b.i; e > 0; e-- ) r *= base;
				return Val::integer( r );
			}
			return Val::real( pow(a.num(), b.num()) );
		}
		throw PyError( "unknown operator " + op );
	}

	bool compare( const string &op, const Val &a, const Val &b )
	{
		if( op == "==" || op == "!=" )
		{
			bool eq;
			if( a.isNum() && b.isNum() ) eq = a.num() == b.num() && (!(a.isIntLike() && b.isIntLike()) || a.i == b.i);
			else if( a.t != b.t ) eq = false;
			else if( a.t == Val::STR ) eq = a.s == b.s;
			else eq = true;   // None == None
			return op == "==" ? eq : !eq;
		}

		int c;
		if( a.isNum() && b.isNum() )
		{
			if( a.isIntLike() && b.isIntLike() ) c = a.i < b.i ? -1 : (a.i > b.i ? 1 : 0);
			else c = a.num() < b.num() ? -1 : (a.num() > b.num() ? 1 : 0);
		}
		else if( a.t == Val::STR && b.t == Val::STR )
			c = a.s.compare( b.s );
		else
			throw PyError( "'" + op + "' not supported between instances of '" + typeName(a) + "' and '" + typeName(b) + "'" );

		if( op == "<" ) return c < 0;
		if( op == "<=" ) return c <= 0;
		if( op == ">" ) return c > 0;
		return c >= 0;
	}

	Val call( const string &fn, const vector<Val> &args )
	{
		auto need = [&]( size_t lo, size_t hi )
		{
			if( args.size() < lo || args.size() > hi )
				throw PyError( fn + "() takes the wrong number of arguments" );
		};

		if( fn == "min" || fn == "max" )
		{
			if( args.empty() ) throw PyError( fn + " expected at least 1 argument, got 0" );
			Val best = args[0];
			for( size_t k = 1; k < args.size(); k++ )
				if( compare(fn == "min" ? "<" : ">", args[k], best) )
					best = args[k];
			return best;
		}
		if( fn == "abs" )
		{
			need( 1, 1 );
			const Val &a = args[0];
			if( a.isIntLike() ) return Val::integer( a.i < 0 ? -a.i : a.i );
			if( a.t == Val::FLOAT ) return Val::real( fabs(a.f) );
			throw PyError( string("bad operand type for abs(): '") + typeName(a) + "'" );
		}
		if( fn == "int" )
		{
			need( 1, 1 );
			const Val &a = args[0];
			if( a.isIntLike() ) return Val::integer( a.i );
			if( a.t == Val::FLOAT ) return Val::integer( (long long)trunc(a.f) );
			if( a.t == Val::STR ) return Val::integer( strtoll(a.s.c_str(), NULL, 10) );
			throw PyError( "int() argument must be a string or a number" );
		}
		if( fn == "float" )
		{
			need( 1, 1 );
			const Val &a = args[0];
			if( a.isNum() ) return Val::real( a.num() );
			if( a.t == Val::STR ) return Val::real( strtod(a.s.c_str(), NULL) );
			throw PyError( "float() argument must be a string or a number" );
		}
		if( fn == "bool" )
		{
			need( 0, 1 );
			return Val::boolean( args.empty() ? false : truthy(args[0]) );
		}
		if( fn == "str" )
		{
			need( 0, 1 );
			return Val::str( args.empty() ? "" : toStr(args[0]) );
		}
		if( fn == "round" )
		{
			need( 1, 2 );
			const Val &a = args[0];
			if( !a.isNum() ) throw PyError( "type doesn't define __round__ method" );
			if( args.size() == 1 )
			{
				if( a.isIntLike() ) return Val::integer( a.i );
				return Val::integer( (long long)nearbyint(a.f) );   // banker's rounding, like Python 3
			}
			double scale = pow( 10.0, args[1].num() );
			return Val::real( nearbyint(a.num() * scale) / scale );
		}
		throw PyError( "name '" + fn + "' is not defined" );
	}

	Val eval( const Node &n )
	{
		switch( n.kind )
		{
		case Node::LIT:
			return n.val;
		case Node::UNARY:
			{
				Val v = eval( *n.kids[0] );
				if( !v.isNum() ) throw PyError( "bad operand type for unary " + n.op + ": '" + typeName(v) + "'" );
				if( n.op == "+" ) return v.isIntLike() ? Val::integer( v.i ) : v;
				return v.isIntLike() ? Val::integer( -v.i ) : Val::real( -v.f );
			}
		case Node::BIN:
			return binary( n.op, eval(*n.kids[0]), eval(*n.kids[1]) );
		case Node::AND:
			{
				Val l = eval( *n.kids[0] );
				return truthy( l ) ? eval( *n.kids[1] ) : l;
			}
		case Node::OR:
			{
				Val l = eval( *n.kids[0] );
				return truthy( l ) ? l : eval( *n.kids[1] );
			}
		case Node::NOT:
			return Val::boolean( !truthy(eval(*n.kids[0])) );
		case Node::TERNARY:
			return truthy( eval(*n.kids[0]) ) ? eval( *n.kids[1] ) : eval( *n.kids[2] );
		case Node::COMPARE:
			{
				Val l = eval( *n.kids[0] );
				for( size_t k = 0; k < n.cmpOps.size(); k++ )
				{
					Val r = eval( *n.kids[k + 1] );
					if( !compare(n.cmpOps[k], l, r) )
						return Val::boolean( false );
					l = r;
				}
				return Val::boolean( true );
			}
		case Node::CALL:
			{
				vector<Val> args;
				for( const NodeP &k : n.kids )
					args.push_back( eval(*k) );
				return call( n.op, args );
			}
		}
		throw PyError( "internal error" );
	}
}

namespace proplib
{
	bool PyExprEval( const string &expr, string &result )
	{
		try
		{
			vector<Tok> toks = tokenize( expr );
			Parser parser( toks );
			NodeP root = parser.parseAll();
			result = toStr( eval(*root) );
			return true;
		}
		catch( const PyError &e )
		{
			result = e.what();
			return false;
		}
	}
}
