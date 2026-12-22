//Runs a graph file in the console, or the tests:
//	litegraph_cpp [file.json] [seconds]		(default: data/events2.JSON for 3 seconds)
//	litegraph_cpp --test [data folder]
#include <iostream>
#include <string>
#include <chrono>
#include <thread>
#include <cstdlib>

#include "../../src/litegraph.h"

int runTests(const std::string& data_folder); //tests/tests.cpp

//the data folder from the root of the repo or from this folder (the working folder of Visual Studio)
static std::string findData(const std::string& name)
{
	const char* prefixes[] = { "", "../../" };
	for (const char* p : prefixes)
	{
		std::string content;
		if (LiteGraph::readFile(std::string(p) + name, content))
			return std::string(p) + name;
	}
	return name;
}

int main(int argc, char** argv)
{
	std::string arg = argc > 1 ? argv[1] : "";
	if (arg == "--test")
	{
		std::string folder;
		if (argc > 2)
			folder = argv[2];
		else
		{
			folder = findData("data/graph.JSON");
			folder = folder.substr(0, folder.rfind('/'));
		}
		return runTests(folder);
	}

	std::cout << "LiteGraph native\n*********************\n";
	std::string filename = arg.size() ? arg : findData("data/events2.JSON");
	double seconds = argc > 2 ? atof(argv[2]) : 3.0;

	//register your own node types here, with LiteGraph::registerNodeType<MyNode>("category/name", "Title")
	LiteGraph::LGraph graph; //the first graph registers the base node types
	std::cout << "Node types registered: " << LiteGraph::node_types.size() << std::endl;
	std::cout << "Loading graph " << filename << std::endl;
	if (!graph.load(filename))
	{
		std::cout << "the graph could not be loaded (or loaded with errors)" << std::endl;
		if (graph.nodes.empty())
			return 1;
	}
	std::cout << graph.nodes.size() << " nodes, " << graph.links.size() << " links. Running for " << seconds << " s" << std::endl;

	const float dt = 0.01f;
	for (double t = 0; t < seconds; t += dt)
	{
		graph.runStep(dt);
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	for (auto& it : graph.outputs)
		std::cout << "output " << it.first << ": " << LiteGraph::toString(&it.second) << std::endl;
	return 0;
}
