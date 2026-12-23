#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <mutex>

namespace tele
{
// Rasterise once per completed gesture. The audio thread only looks up a
// cell and the vector to its nearest edge, even for disjoint loops or holes.
struct Lasso
{
    static constexpr int cols = 512, rows = 256;
    using Bits = std::array<unsigned char,cols*rows/8>;
    Bits bits {};
    juce::Rectangle<float> bounds;
    struct Edge
    {
        short x = 2048, y = 2048; // half cells
        int squared() const { return x*x+4*y*y; }
    };
    std::vector<Edge> edges;

    static bool contains(const Bits& data,int i) { return (data[i/8] & (1 << (i%8))) != 0; }
    bool contains(int i) const { return contains(bits,i); }
    static int index(float x, float y)
    {
        return std::clamp(int(y*rows),0,rows-1)*cols+std::clamp(int(x*cols),0,cols-1);
    }

    explicit Lasso(const Bits& data) : bits(data), edges(cols*rows)
    {
        juce::Rectangle<int> extent;
        // Two chamfer sweeps propagate the nearest boundary point. The
        // scene border itself is not a transition (as for full-width boxes).
        for (int step : {1,-1})
            for (int j = 0; j < cols*rows; ++j)
            {
                const int i = step == 1 ? j : cols*rows-1-j;
                const int x = i%cols, y = i/cols;
                if (step == 1 && contains(i))
                    extent = extent.getUnion({x,y,1,1});
                auto visit = [&](int dx,int dy)
                {
                    if (x+dx < 0 || x+dx >= cols || y+dy < 0 || y+dy >= rows) return;
                    const int neighbour = i+dy*cols+dx;
                    Edge next {short(dx),short(dy)};
                    if (contains(neighbour) == contains(i))
                    {
                        const auto e = edges[neighbour];
                        if (e.x == 2048) return;
                        next = {short(e.x+2*dx),short(e.y+2*dy)};
                    }
                    if (next.squared() < edges[i].squared()) edges[i] = next;
                };
                visit(-step,0);
                for (int dx = -1; dx <= 1; ++dx) visit(dx,-step);
            }
        bounds = extent.toFloat()/juce::Point<float>(cols,rows);
    }

    float inside(float x,float y,float horizontal,float vertical) const
    {
        const int i = index(x,y);
        const auto e = edges[i];
        const float u = e.x*(.5f/cols), v = e.y*(.5f/rows);
        const float span = std::sqrt(u*u*horizontal*horizontal+v*v*vertical*vertical);
        const float delta = span > 0 ? std::min(.5f,(u*u+v*v)/span) : .5f;
        const float t = contains(i) ? .5f+delta : .5f-delta;
        return t*t*(3-2*t);
    }

    float distance(float x,float y,float aspect) const
    {
        const auto e = edges[index(x,y)];
        const float u = e.x*(.5f/cols)*aspect, v = e.y*(.5f/rows);
        return std::sqrt(u*u+v*v);
    }

    enum Operation { replace, add, remove };
    static std::shared_ptr<const Lasso> draw(juce::Path path, Operation op, const Lasso* previous)
    {
        path.closeSubPath();
        path.setUsingNonZeroWinding(false);
        juce::Image image(juce::Image::SingleChannel,cols,rows,true,juce::SoftwareImageType{});
        {
            juce::Graphics g(image);
            g.setColour(juce::Colours::white);
            g.fillPath(path,juce::AffineTransform::scale(cols,rows));
        }
        Bits result {};
        if (previous && op != replace) result = previous->bits;
        bool hit = false;
        juce::Image::BitmapData pixels(image,juce::Image::BitmapData::readOnly);
        for (int y = 0; y < rows; ++y)
        {
            const auto* line = pixels.getLinePointer(y);
            for (int x = 0; x < cols; ++x)
                if (line[x] >= 128)
                {
                    hit = true;
                    const int i = y*cols+x;
                    if (op == remove) result[i/8] &= ~(1 << (i%8));
                    else result[i/8] |= 1 << (i%8);
                }
        }
        if (!hit || (previous && previous->bits == result)) return {};
        return std::make_shared<Lasso>(result);
    }
};

// Editor-only translation. Partition once and always preview from the original
// cells so crossing another island or backing away from an edge is reversible.
class LassoMove
{
    static constexpr int cols = Lasso::cols, rows = Lasso::rows;
    Lasso::Bits stationary;
    std::vector<int> cells;
    juce::Rectangle<int> extent;
    bool exclusive;

public:
    LassoMove(const Lasso& source,int seed,bool all,bool xorOverlap)
        : stationary(source.bits), exclusive(xorOverlap)
    {
        auto take = [&](int i)
        {
            if (!Lasso::contains(stationary,i)) return;
            stationary[i/8] &= ~(1 << (i%8));
            cells.push_back(i);
            extent = extent.getUnion({i%cols,i/cols,1,1});
        };
        if (all)
        {
            for (int i = 0; i < cols*rows; ++i) take(i);
            return;
        }
        take(seed);
        for (size_t j = 0; j < cells.size(); ++j)
        {
            const int i = cells[j];
            if (i%cols > 0) take(i-1);
            if (i%cols < cols-1) take(i+1);
            if (i >= cols) take(i-cols);
            if (i < cols*(rows-1)) take(i+cols);
        }
    }

    bool empty() const { return cells.empty(); }

    Lasso::Bits translated(int dx,int dy) const
    {
        dx = std::clamp(dx,-extent.getX(),cols-extent.getRight());
        dy = std::clamp(dy,-extent.getY(),rows-extent.getBottom());
        auto bits = stationary;
        for (int cell : cells)
        {
            const int i = cell+dy*cols+dx;
            if (exclusive) bits[i/8] ^= 1 << (i%8);
            else bits[i/8] |= 1 << (i%8);
        }
        return bits;
    }
};

// Non-audio writers and editor readers share an immutable snapshot. The
// audio consumer swaps slot indices only. Old masks die on the writer.
class LassoStore
{
public:
    using Snapshot = std::shared_ptr<const Lasso>;
    void publish(Snapshot value)
    {
        const std::lock_guard lock(mutex);
        latest = std::move(value);
        slots[writer] = latest;
        writer = pending.exchange(writer | dirty) & ~dirty;
    }
    Snapshot snapshot() const
    {
        const std::lock_guard lock(mutex);
        return latest;
    }
    const Lasso* readAudio() noexcept
    {
        if (pending.load() & dirty) reader = pending.exchange(reader) & ~dirty;
        return slots[reader].get();
    }
private:
    static constexpr int dirty = 4;
    static_assert(std::atomic<int>::is_always_lock_free);
    mutable std::mutex mutex;
    Snapshot latest, slots[3];
    int reader = 0, writer = 1;
    std::atomic<int> pending {2};
};
}
