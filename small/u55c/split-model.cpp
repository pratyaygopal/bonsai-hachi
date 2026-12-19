// Use the hardware runner's exact address layout for offline bank preparation.
#include "pack.h"
#include <string>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

int main(int argc, char **argv) try {
    if (argc != 3) throw std::runtime_error("usage: split-model weights.bin output-directory");
    std::ifstream image(argv[1], std::ios::binary);
    std::vector<Word> model(layout::KV);
    if (!image.read(reinterpret_cast<char *>(model.data()), model.size()*sizeof(Word)) ||
        image.peek() != std::ifstream::traits_type::eof())
        throw std::runtime_error("invalid packed model");
    std::array<std::vector<WeightBeat>,4> storage;
    std::array<WeightBeat *,4> banks;
    for (unsigned p=0; p<banks.size(); ++p) {
        storage[p].resize(BankBytes/sizeof(WeightBeat));
        banks[p]=storage[p].data();
    }
    split_weights(model.data(),banks);
    for (unsigned p=0; p<banks.size(); ++p) {
        auto file=std::string(argv[2])+"/weights"+std::to_string(p)+".bin";
        std::ofstream out(file, std::ios::binary);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out.write(reinterpret_cast<const char *>(banks[p]), BankBytes);
        out.close();
    }
    return 0;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
