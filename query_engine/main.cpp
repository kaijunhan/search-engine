#include <iostream>
#include "parser.h"
#include "ISR.h"

Self::string query = "+(cat OR \"red fox\") AND -(dog || wolf) bird \"polar bear\"";

int main(int argc, char *argv[]) {
    std::cout << QueryParser(query).FindConstraint()->debugString() << std::endl;
    return 0;
}