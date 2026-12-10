#include <iostream>
#include "ini_parser.h"

int main() {
    try {
        ini_parser parser("config.ini");

        std::cout << parser.get_value<double>("Section1.var1") << "\n";
        std::cout << parser.get_value<std::string>("Section1.var2") << "\n";
        std::cout << parser.get_value<std::string>("Section1.var3") << "\n";
        std::cout << parser.get_value<int>("Section2.var1") << "\n";
        std::cout << "[" << parser.get_value<std::string>("Section4.Mode") << "]\n";

        parser.get_value<int>("Section2.vr1");
    } catch (const std::exception& e) {
        std::cerr << "Ошибка: " << e.what() << "\n";
        return 1;
    }
}
