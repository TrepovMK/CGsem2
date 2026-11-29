#include "Terrain.h"
#include <exception>
#include <iostream>

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::cerr << "Usage: TerrainGenerator <output-directory>\n";
        return 2;
    }
    try
    {
        Terrain::Generate(argv[1]);
        std::cout << "Generated 16 R16/PGM tiles and terrain.json\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
