#include <iostream>
#include <fstream>
#include <vector>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>

using namespace std;

struct Color {
    int r, g, b;
};

struct Bitmap {
    vector<unsigned char> bytes;
    int width, height, bits;
    uint32_t compression, colors;
    uint64_t offset, palette, rowSize;

    // Стандартные маски для 16 бит без сжатия (RGB555).
    uint32_t redMask = 0x7C00;
    uint32_t greenMask = 0x03E0;
    uint32_t blueMask = 0x001F;
};

void loadFile(const char* path, Bitmap& bmp) {
    ifstream file(path, ios::binary);
    if (!file) {
        throw runtime_error("Cannot open file");
    }

    file.seekg(0, ios::end);
    long long size = file.tellg();
    if (size < 54) {
        throw runtime_error("Incomplete BMP header");
    }

    file.seekg(0, ios::beg);
    bmp.bytes.resize(size);
    file.read(reinterpret_cast<char*>(bmp.bytes.data()), size);
    if (!file) {
        throw runtime_error("Cannot read file");
    }
}

uint32_t read16(const vector<unsigned char>& bytes, size_t pos) {
    return bytes[pos] + bytes[pos + 1] * 256;
}

uint32_t read32(const vector<unsigned char>& bytes, size_t pos) {
    return read16(bytes, pos) + read16(bytes, pos + 2) * 65536u;
}

void readHeader(Bitmap& bmp) {
    const auto& bytes = bmp.bytes;
    if (bytes[0] != 'B' || bytes[1] != 'M') {
        throw runtime_error("Invalid BMP signature");
    }

    uint32_t headerSize = read32(bytes, 14);
    if (headerSize < 40) {
        throw runtime_error("Unsupported DIB header");
    }

    bmp.offset = read32(bytes, 10);
    bmp.palette = 14ULL + headerSize;
    bmp.width = int32_t(read32(bytes, 18));
    bmp.height = int32_t(read32(bytes, 22));
    bmp.bits = read16(bytes, 28);
    bmp.compression = read32(bytes, 30);
    bmp.colors = read32(bytes, 46);

    if (bmp.width <= 0 || bmp.height == 0 || read16(bytes, 26) != 1) {
        throw runtime_error("Invalid dimensions or plane count");
    }
    if (bmp.offset < bmp.palette || bmp.offset > bytes.size()) {
        throw runtime_error("Invalid pixel offset");
    }

    int bits = bmp.bits;
    if (bits != 1 && bits != 4 && bits != 8 && bits != 16 && bits != 24 && bits != 32) {
        throw runtime_error("Unsupported color depth");
    }

    // Сначала округляем число бит до целого байта, затем добавляем padding.
    uint64_t rowBytes = (uint64_t(bmp.width) * bits + 7) / 8;
    int padding = (4 - rowBytes % 4) % 4;
    bmp.rowSize = rowBytes + padding;

    uint64_t rows = abs(int64_t(bmp.height));
    if (rows > (bytes.size() - bmp.offset) / bmp.rowSize) {
        throw runtime_error("Incomplete pixel data");
    }
}

void prepareColors(Bitmap& bmp) {
    if (bmp.compression == 3 && (bmp.bits == 16 || bmp.bits == 32)) {
        if (bmp.offset < 66) {
            throw runtime_error("Missing color masks");
        }
        bmp.redMask = read32(bmp.bytes, 54);
        bmp.greenMask = read32(bmp.bytes, 58);
        bmp.blueMask = read32(bmp.bytes, 62);

        uint32_t r = bmp.redMask, g = bmp.greenMask, b = bmp.blueMask;
        if (r == 0 || g == 0 || b == 0 || (r & g) || (r & b) || (g & b)) {
            throw runtime_error("Invalid color masks");
        }
    } else if (bmp.compression != 0) {
        throw runtime_error("Unsupported BMP compression");
    }

    if (bmp.bits <= 8) {
        unsigned maxColors = 1u << bmp.bits;
        if (bmp.colors == 0) {
            bmp.colors = maxColors;
        }
        if (bmp.colors > maxColors || bmp.palette + 4ULL * bmp.colors > bmp.offset) {
            throw runtime_error("Invalid palette");
        }
    }
}

void printHeader(const Bitmap& bmp) {
    const auto& bytes = bmp.bytes;
    cout << "2b headers.bitmap_signature : " << bytes[0] << bytes[1] << '\n';
    cout << "4b headers.bitmap_file_size : " << read32(bytes, 2) << '\n';
    cout << "4b headers.bitmap_data_offset : " << bmp.offset << '\n';
    cout << "4b headers.bitmap_info_header_size : " << read32(bytes, 14) << '\n';
    cout << "4b headers.bitmap_width : " << bmp.width << '\n';
    cout << "4b headers.bitmap_height : " << bmp.height << '\n';
    cout << "2b headers.bitmap_planes : " << read16(bytes, 26) << '\n';
    cout << "2b headers.bitmap_bits_per_pixel : " << bmp.bits << '\n';
    cout << "4b headers.bitmap_compression : " << bmp.compression << '\n';
    cout << "4b headers.bitmap_image_size : " << read32(bytes, 34) << '\n';
    cout << "4b headers.bitmap_XpixelsPerM : " << int32_t(read32(bytes, 38)) << '\n';
    cout << "4b headers.bitmap_YpixelsPerM : " << int32_t(read32(bytes, 42)) << '\n';
    cout << "4b headers.bitmap_ColorsUsed : " << read32(bytes, 46) << '\n';
    cout << "4b headers.bitmap_ColorsImportant : " << read32(bytes, 50) << '\n';
}

// Оставляем один канал и переводим его значение в диапазон от 0 до 255.
int getChannel(uint32_t pixel, uint32_t mask) {
    uint32_t value = pixel & mask;
    while ((mask & 1) == 0) {
        value >>= 1;
        mask >>= 1;
    }
    return uint64_t(value) * 255 / mask;
}

// Координаты отсчитываем от верхнего левого угла.
Color getPixel(const Bitmap& bmp, uint64_t x, uint64_t y) {
    if (bmp.height > 0) {
        y = bmp.height - 1 - y;
    }

    const auto& bytes = bmp.bytes;
    uint64_t pos = bmp.offset + y * bmp.rowSize + x * bmp.bits / 8;

    if (bmp.bits <= 8) {
        unsigned index = bytes[pos];
        if (bmp.bits == 4) {
            // В одном байте два индекса. Левый занимает старшие 4 бита.
            if (x % 2 == 0) {
                index = index / 16;
            } else {
                index = index % 16;
            }
        } else if (bmp.bits == 1) {
            index = (index >> (7 - x % 8)) & 1;
        }
        if (index >= bmp.colors) {
            throw runtime_error("Invalid palette index");
        }
        pos = bmp.palette + index * 4;
    } else if (bmp.bits == 16 || bmp.compression == 3) {
        uint32_t pixel = read16(bytes, pos);
        if (bmp.bits == 32) {
            pixel = read32(bytes, pos);
        }
        return {getChannel(pixel, bmp.redMask),
                getChannel(pixel, bmp.greenMask),
                getChannel(pixel, bmp.blueMask)};
    }

    // В палитре и обычных 24- и 32-битных BMP порядок цветов B, G, R.
    return {bytes[pos + 2], bytes[pos + 1], bytes[pos]};
}

void printColor(const char* name, Color color) {
    cout << name << " R: " << color.r << " G: " << color.g << " B: " << color.b << '\n';
}

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "image.bmp";
    Bitmap bmp;
    try {
        loadFile(path, bmp);
        readHeader(bmp);
        printHeader(bmp);
        prepareColors(bmp);

        int right = bmp.width - 1;
        int bottom = abs(int64_t(bmp.height)) - 1;
        printColor("Top left", getPixel(bmp, 0, 0));
        printColor("Top right", getPixel(bmp, right, 0));
        printColor("Bottom left", getPixel(bmp, 0, bottom));
        printColor("Bottom right", getPixel(bmp, right, bottom));
    } catch (const exception& error) {
        cerr << path << ": " << error.what() << '\n';
        return 1;
    }
    return 0;
}
