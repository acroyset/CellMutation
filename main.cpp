#include <iostream>
#include <thread>
#include "Cell.h"
#include <filesystem>
#include <regex>
#include "float2.h"
#include "Image.h"
#include "VectorField.h"

//#define STB_IMAGE_WRITE_IMPLEMENTATION
//#include "stb_image_write.h"

namespace fs = std::filesystem;

class ThreadPool {
    std::vector<std::thread> workers;
    std::vector<std::function<void()>> tasks;
    std::mutex queue_mutex;
    std::condition_variable cv;
    std::condition_variable finished_cv;
    bool stop = false;
    size_t active_tasks = 0;  // Tracks how many tasks are currently running
    std::atomic<size_t> total_enqueued{0};
    std::atomic<size_t> total_completed{0};

public:
    explicit ThreadPool(const size_t threads) {
        for (size_t i = 0; i < threads; ++i) {
            workers.emplace_back([this] {
                while (true) {
                    std::function<void()> task;
                    {
                        std::unique_lock<std::mutex> lock(this->queue_mutex);
                        this->cv.wait(lock, [this] {
                            return this->stop || !this->tasks.empty();
                        });

                        if (this->stop && this->tasks.empty())
                            return;

                        task = std::move(this->tasks.back());
                        this->tasks.pop_back();
                        ++active_tasks;
                    }

                    task();

                    {
                        std::unique_lock<std::mutex> lock(this->queue_mutex);
                        --active_tasks;
                        ++total_completed;
                        if (tasks.empty() && active_tasks == 0) {
                            finished_cv.notify_all();
                        }
                    }
                }
            });
        }
    }

    ~ThreadPool() {
        {
            std::unique_lock<std::mutex> lock(queue_mutex);
            stop = true;
        }
        cv.notify_all();
        for (auto &worker : workers)
            worker.join();
    }

    void enqueue(std::function<void()> task) {
        {
            std::unique_lock<std::mutex> lock(queue_mutex);
            tasks.push_back(std::move(task));
            ++total_enqueued;
        }
        cv.notify_one();
    }

    // Wait for all tasks to finish
    void wait_for_tasks() {
        std::unique_lock<std::mutex> lock(queue_mutex);
        finished_cv.wait(lock, [this] {
            return tasks.empty() && active_tasks == 0;
        });
    }

    size_t tasks_left() {
        std::unique_lock<std::mutex> lock(queue_mutex);
        return total_enqueued - total_completed;
    }

};

class Timer {
    std::chrono::steady_clock::time_point start;
    std::chrono::steady_clock::time_point pause;
    bool paused = false;

public:
    explicit Timer(const bool paused = false) {
        start = std::chrono::steady_clock::now();
        this->paused = paused;
        if (paused) {
            pause = std::chrono::steady_clock::now();
        }
    }

    int reset() {
        const std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
        const int t = int(std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count());
        start = end;
        return t;
    }
    [[nodiscard]] int elapsed() const {
        const std::chrono::time_point<std::chrono::steady_clock>::duration offset = paused ? std::chrono::steady_clock::now() - pause : std::chrono::time_point<std::chrono::steady_clock>::duration(0);
        const std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
        const int t = int(std::chrono::duration_cast<std::chrono::milliseconds>(end - start - offset).count());
        return t;
    }
    void start_stop() {
        if (paused) {
            paused = false;
            const std::chrono::time_point<std::chrono::steady_clock>::duration elapsed =
                    std::chrono::steady_clock::now() - pause;
            start += elapsed;
        } else {
            paused = true;
            pause = std::chrono::steady_clock::now();
        }
    }
};

static std::string next_numbered_png(const fs::path& dir, int pad, int offset) {
    fs::create_directories(dir);

    // Match exactly "<number>.png"
    std::regex re(R"(^(\d+)\.png$)", std::regex::icase);
    size_t max_idx = 0;

    if (fs::exists(dir) && fs::is_directory(dir)) {
        for (const auto& entry : fs::directory_iterator(dir)) {
            if (!entry.is_regular_file()) continue;
            const auto name = entry.path().filename().string();
            std::smatch m;
            if (std::regex_match(name, m, re)) {
                try {
                    size_t n = std::stoull(m[1].str());
                    if (n > max_idx) max_idx = n;
                } catch (...) { /* ignore non-numeric overflow, etc. */ }
            }
        }
    }

    size_t next = max_idx + 1 + offset;
    std::ostringstream oss;
    if (pad > 0) oss << std::setw(pad) << std::setfill('0');
    oss << next;
    return (dir / (oss.str() + ".png")).string();
}

void makePng(const std::vector<Cell> &cells, const int2 size, int offset = 0) {
    const std::string outPath = next_numbered_png("output_images", 4, offset); // or pad=4 for 0001.png

    auto* newData = new unsigned char[size.x * size.y * 3];
    for (int y = 0; y < size.y; ++y) {
        for (int x = 0; x < size.x; ++x) {
            int index = y*size.x + x;
            const Cell& cell = cells[y*size.x + x];
            newData[3*index] = int(cell.color.x);
            newData[3*index+1] = int(cell.color.y);
            newData[3*index+2] = int(cell.color.z);
        }
    }
    stbi_write_png(outPath.c_str(), size.x, size.y, 3, newData, size.x * 3);
    delete[] newData;
}

std::vector<int> createStartPoints(std::vector<Cell> &cells, const int2 size, int n = 1) {
    std::vector<int> startPoints;

    for (int i = 0; i < n; i++) {
        int2 pos(rand()%size.x, rand()%size.y);
        int index = pos.y * size.x + pos.x;
        Cell& startCell = cells[index];

        startCell.state = READY;
        float3 color = {float(rand()%25500)/100, float(rand()%25500)/100, float(rand()%25500)/100};
        startCell.color = color;

        startPoints.emplace_back(index);
    }
    return startPoints;
}

void spread(int x, int y, std::vector<Cell>& cells, std::vector<int>& newReadyCells, int& done, int2 size, float spreadChange) {
    int index = y * size.x + x;
    Cell& cell = cells[index];

    const int x_min = (x > 0) ? -1 : 0;
    const int x_max = (x < size.x - 1) ? 1 : 0;
    const int y_min = (y > 0) ? -1 : 0;
    const int y_max = (y < size.y - 1) ? 1 : 0;

    bool ready = true;
    for (int yOffset = y_min; yOffset <= y_max; yOffset++) {
        for (int xOffset = x_min; xOffset <= x_max; xOffset++) {
            if (xOffset == 0 && yOffset == 0) continue;

            const int neighbor_idx = index + yOffset*size.x + xOffset;
            const int countdown_idx = (xOffset+1) + (yOffset+1)*3;

            if (cell.countdown[countdown_idx] == 0) {
                cell.state = FILLED;

                Cell& newCell = cells[neighbor_idx];
                if (newCell.state == EMPTY) {
                    const float3 change = {
                        spreadChange*(float(rand()%255)-127.5f),
                        spreadChange*(float(rand()%255)-127.5f),
                        spreadChange*(float(rand()%255)-127.5f)
                    };

                    newCell.add(cell, change);

                    newCell.state = READY;

                    newReadyCells.push_back(neighbor_idx);
                }
            } else {
                cell.countdown[countdown_idx] --;
                ready = false;
            }
        }
    }
    if (!ready) {
        newReadyCells.push_back(index);
    } else {
        done ++;
    }
}

int main() {

    ThreadPool pool(8);

    for (int i = 0; i < 8; i++) {
        pool.enqueue([i] {
            Timer timer;
            Timer t;

            srand(time(nullptr));

            int2 size(2560, 1600);
            float probability = 0.01;
            float spreadChange = 0.025;

            int scale = 100;
            VectorField vectorField(size, scale);

            //vectorField.displayVectorField(size);

            std::cout << "Vector field created - " << t.reset() << "ms" << std::endl;

            int done = 0;
            int totalCells = size.x * size.y;

            std::vector<float2> offsets = {
                {-1, -1}, {0, -1}, {1, -1},
                {-1, 0}, {0,0},{1, 0},
                {-1, 1}, {0, 1}, {1, 1}
            };
            for (float2& v : offsets) {
                v = v.normalize();
            }

            std::vector<Cell> cells;
            cells.reserve(size.x*size.y);
            for (int y = 0; y < size.y; ++y) {
                for (int x = 0; x < size.x; ++x) {
                    float2 v = vectorField.findVector(x, y);

                    std::vector<float> p = {};
                    for (float2& o : offsets) {
                        float weight = o.dot(v)/2 + 0.5f;
                        weight *= probability;
                        if (weight <= 0.001) weight = 0.001;
                        if (o.x == 0 and o.y == 0) weight = 0;
                        p.emplace_back(weight);
                    }

                    cells.emplace_back(p);
                }
            }

            std::cout << "Cells created - " << float(t.reset())/1000 << "s" << std::endl;

            std::vector<int> readyCells;
            std::vector<int> newReadyCells;

            readyCells.reserve(totalCells/100);
            newReadyCells.reserve(totalCells/100);

            readyCells = createStartPoints(cells, size, 1);

            while (!readyCells.empty()) {
                std::cout << "\r" << (float(done)/float(totalCells)*100) << "%" << std::flush;
                newReadyCells.clear();


                for (int index : readyCells) {
                    const int x = index % size.x;
                    const int y = index / size.x;
                    spread(x, y, cells, newReadyCells, done, size, spreadChange);
                }

                readyCells.swap(newReadyCells);
            }

            std::cout << "\rSpread Complete - " << float(t.reset())/1000 << "s" << std::endl;

            makePng(cells, size, i);

            std::cout << "Png Created - " << float(t.reset())/1000 << "s" << std::endl;

            std::cout << "Image Complete - " << float(timer.elapsed())/1000 << "s" << std::endl;
        });
    }

    pool.wait_for_tasks();
}