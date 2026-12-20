#include "simulation/terrain_file.hpp"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <unistd.h>
#include <zlib.h>

namespace TerrainFile {
// Version 1, little-endian dimensions in X/Y/Z order, then X-fastest material IDs.
static constexpr uint8_t signature[] = {'W', 'T', 'R', 'N', 1};
static constexpr size_t headerSize = sizeof(signature) + 6;

static bool valid(std::span<const uint8_t> map) {
  bool land = false, air = false;
  for (auto id : map) {
    if (id >= TerrainMaterialCount)
      return false;
    air |= id == 0;
    land |= id != 0 && id != WaterMaterial;
  }
  return land && air;
}

std::string load(const std::string& path, Map& map) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  if (!file)
    return "Could not open the terrain file.";
  const auto size = file.tellg();
  constexpr size_t maxCells = GridSize{256, 128}.cells();
  if (size <= 0 || size > std::streamoff(2 * maxCells))
    return "Invalid terrain file size.";
  std::vector<uint8_t> compressed(static_cast<size_t>(size));
  if (!file.seekg(0).read(reinterpret_cast<char*>(compressed.data()), size))
    return "Could not read the terrain file.";

  // Require one complete gzip member including its checksum, with bounded output.
  std::vector<uint8_t> data(headerSize + maxCells + 1);
  z_stream stream{};
  stream.next_in = compressed.data();
  stream.avail_in = compressed.size();
  stream.next_out = data.data();
  stream.avail_out = data.size();
  if (inflateInit2(&stream, MAX_WBITS + 16) != Z_OK)
    return "Could not initialize gzip.";
  const int status = inflate(&stream, Z_FINISH);
  inflateEnd(&stream);
  if (status != Z_STREAM_END || stream.avail_in || stream.total_out < headerSize ||
      !std::equal(std::begin(signature), std::end(signature), data.begin()))
    return "Damaged terrain file or incompatible version.";
  auto dimension = [&](int offset) { return data[offset] | (data[offset + 1] << 8); };
  const GridSize grid{dimension(5), dimension(7)};
  if (!grid.supported() || dimension(9) != grid.width ||
      stream.total_out != headerSize + grid.cells())
    return "Unsupported terrain dimensions or incorrect grid length.";
  const auto ids = std::span(data).subspan(headerSize, stream.total_out - headerSize);
  if (!valid(ids))
    return "Terrain needs valid materials, solid ground and air.";
  map.ids.assign(ids.begin(), ids.end());
  map.grid = grid;
  return {};
}

std::string save(const std::string& path, GridSize grid, std::span<const uint8_t> map) {
  if (!grid.supported() || map.size() != size_t(grid.cells()) || !valid(map))
    return "Invalid terrain grid.";
  uint8_t header[headerSize]{};
  std::copy(std::begin(signature), std::end(signature), header);
  header[5] = header[9] = uint8_t(grid.width);
  header[6] = header[10] = uint8_t(grid.width >> 8);
  header[7] = uint8_t(grid.height);
  // Finish and close the gzip stream before replacing a previous save.
  std::string temp = path + ".XXXXXX";
  int fd = mkstemp(temp.data());
  if (fd < 0)
    return "Could not create a terrain file in this folder.";
  gzFile file = gzdopen(fd, "wb9");
  if (file) {
    bool written = gzwrite(file, header, headerSize) == int(headerSize) &&
                   gzwrite(file, map.data(), map.size()) == int(map.size());
    if (gzclose(file) == Z_OK && written && std::rename(temp.c_str(), path.c_str()) == 0)
      return {};
  } else {
    close(fd);
  }
  std::remove(temp.c_str());
  return "Could not save the terrain file.";
}
} // namespace TerrainFile
