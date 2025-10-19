//
// Created by Andreas Royset on 10/11/25.
//

#ifndef CELL_H
#define CELL_H

#include "int2.h"
#include "float3.h"

enum CellState {
	EMPTY,
	READY,
	FILLED
};

struct Cell {
	float3 color;
	CellState state;
	std::vector<int> countdown;

	explicit Cell(std::vector<float> prob) {
		this->state = EMPTY;
		countdown.resize(9);
		for (int i = 0; i < 9; i++) {
			float p = prob[i];
			float u = float(rand()%10000)/100000;
			this->countdown[i] = int(ceil(log(1-u)/log(1-p)));
		}
	}

	void add(const Cell& cell, const float3 change) {
		color = cell.color;
		color += change;
		color.clamp(0, 255);
	}
};

#endif //CELL_H
