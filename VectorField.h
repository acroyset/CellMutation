//
// Created by Andreas Royset on 10/15/25.
//

#ifndef VECTORFIELD_H
#define VECTORFIELD_H

#include "float2.h"
#include <vector>
#include "Image.h"
#include "int2.h"

inline float lerp(const float a, const float b, const float t) {
	return a*(1-t)+b*t;
}

inline float smoothstep(const float a, const float b, const float t)  {
	float v = -2*t*t*t + 3*t*t;
	return lerp(a, b, v);
}

class VectorField {
	std::vector<float> field;
	int2 size;
	int scale;

	public:

	VectorField(const int2 size, const int scale) {
		this->size = {size.x/scale+2, size.y/scale+2};
		this->scale = scale;
		for (int y = 0; y < size.y; y++) {
			for (int x = 0; x < size.x; x++) {
				float val = 2.0f * float(M_PI) * float(rand()%1000)/1000;
				field.emplace_back(val);
			}
		}
	}

	[[nodiscard]] float2 findVector(const int x, const int y) const {
		const int vx = x/scale;
		const int vy = y/scale;

		const float TL = field[vy*size.x+vx];
		const float TR = field[vy*size.x+vx+1];
		const float BL = field[(vy+1)*size.x+vx];
		const float BR = field[(vy+1)*size.x+vx+1];

		const float xt = float(x - vx*scale)/float(scale);
		const float yt = float(y - vy*scale)/float(scale);

		const float T = lerp(TL, TR, xt);
		const float B = lerp(BL, BR, xt);

		const float a = lerp(T, B, yt);

		return {cos(a), sin(a)};
	}

	void displayVectorField(const int2 size, const std::string &filename = "test.png") const {
		const Image image(size.x, size.y);

		for (int x = 0; x < size.x; x += 30) {
			for (int y = 0; y < size.y; y += 30) {
				const float2 v = findVector(x, y);
				image.drawCircle(x,y, 2);
				image.drawLine(x,y,int(v.x*30)+x, int(v.y*30)+y);
			}
		}

		for (int x = 0; x < size.x; x += scale) {
			for (int y = 0; y < size.y; y += scale) {
				const float2 v = findVector(x, y);
				image.drawCircle(x,y, 5);
				image.drawLine(x,y,int(v.x*30)+x, int(v.y*30)+y, 5);
			}
		}

		image.makePng(filename);
	}

};

#endif //VECTORFIELD_H
