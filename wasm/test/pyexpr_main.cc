// Reads one expression per line; prints "S <result>" or "F <error>".
#include <iostream>
#include <string>
#include "proplib/pyexpr.h"
int main()
{
	std::string line, out;
	while( std::getline(std::cin, line) )
	{
		bool ok = proplib::PyExprEval( line, out );
		std::cout << (ok ? "S " : "F ") << out << "\n";
	}
}
