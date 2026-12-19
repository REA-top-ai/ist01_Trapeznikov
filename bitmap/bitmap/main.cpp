#include <iostream>
#include <fstream>
#include <cstdint>

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "image.bmp";

    std::ifstream file(path, std::ios::binary);

    if (!file) {
        std::cerr << "Failed to open file: " << path << std::endl;
        return 1;
    }

    // Читаем BMP-заголовок
    unsigned char header[54];

    file.read(reinterpret_cast<char*>(header), 54);

    if (!file) {
        std::cerr << "Failed to read BMP header" << std::endl;
        return 1;
    }

    // Проверяем, что это BMP
    if (header[0] != 'B' || header[1] != 'M') {
        std::cerr << "This is not a BMP file" << std::endl;
        return 1;
    }

    // Получаем параметры изображения
    uint32_t pixelOffset =
        header[10] |
        (header[11] << 8) |
        (header[12] << 16) |
        (header[13] << 24);

    int32_t width =
        header[18] |
        (header[19] << 8) |
        (header[20] << 16) |
        (header[21] << 24);

    int32_t height =
        header[22] |
        (header[23] << 8) |
        (header[24] << 16) |
        (header[25] << 24);

    uint16_t bitsPerPixel =
        header[28] |
        (header[29] << 8);

    std::cout << "BMP file successfully opened!" << std::endl;
    std::cout << "Width: " << width << std::endl;
    std::cout << "Height: " << height << std::endl;
    std::cout << "Bits per pixel: " << bitsPerPixel << std::endl;
    std::cout << "Pixel data offset: " << pixelOffset << std::endl;

    // Для нашей lena.bmp ожидаем 24 бита на пиксель
    if (bitsPerPixel != 24) {
        std::cerr << "This program currently supports only 24-bit BMP"
                  << std::endl;
        return 1;
    }

    // Размер одной строки с учетом выравнивания до 4 байт
    int rowSize = ((width * 3 + 3) / 4) * 4;

    // Функция получения цвета одного пикселя
    auto printPixel = [&](const char* name, int x, int y) {
        int fileRow = height - 1 - y;

        std::streamoff position =
            pixelOffset +
            static_cast<std::streamoff>(fileRow) * rowSize +
            static_cast<std::streamoff>(x) * 3;

        file.seekg(position);

        unsigned char blue;
        unsigned char green;
        unsigned char red;

        file.read(reinterpret_cast<char*>(&blue), 1);
        file.read(reinterpret_cast<char*>(&green), 1);
        file.read(reinterpret_cast<char*>(&red), 1);

        std::cout << name << ":" << std::endl;
        std::cout << "R: " << static_cast<int>(red)
                  << " G: " << static_cast<int>(green)
                  << " B: " << static_cast<int>(blue)
                  << std::endl;
    };

    // Четыре угла изображения
    printPixel("Top-left", 0, 0);
    printPixel("Top-right", width - 1, 0);
    printPixel("Bottom-left", 0, height - 1);
    printPixel("Bottom-right", width - 1, height - 1);

    return 0;
}