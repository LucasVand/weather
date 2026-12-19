#include "simulation/terrain_file.hpp"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <unistd.h>
#include <zlib.h>

namespace TerrainFile {
// Version 1, little-endian dimensions in X/Y/Z order, then X-fastest material IDs.
static constexpr uint8_t header[] = {
    'W', 'T', 'R', 'N', 1, uint8_t(CellsAcross), CellsAcross >> 8,
    uint8_t(CellsHigh), CellsHigh >> 8, uint8_t(CellsAcross), CellsAcross >> 8};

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

std::string load(const std::string& path, std::vector<uint8_t>& map) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  if (!file)
    return "Could not open the terrain file.";
  const auto size = file.tellg();
  constexpr size_t maxCells = 256 * CellsHigh * 256;
  if (size <= 0 || size > std::streamoff(2 * maxCells))
    return "Invalid terrain file size.";
  std::vector<uint8_t> compressed(static_cast<size_t>(size));
  if (!file.seekg(0).read(reinterpret_cast<char*>(compressed.data()), size))
    return "Could not read the terrain file.";

  // Require one complete gzip member including its checksum, with bounded output.
  std::vector<uint8_t> data(sizeof(header) + maxCells + 1);
  z_stream stream{};
  stream.next_in = compressed.data();
  stream.avail_in = compressed.size();
  stream.next_out = data.data();
  stream.avail_out = data.size();
  if (inflateInit2(&stream, MAX_WBITS + 16) != Z_OK)
    return "Could not initialize gzip.";
  const int status = inflate(&stream, Z_FINISH);
  inflateEnd(&stream);
  if (status != Z_STREAM_END || stream.avail_in || stream.total_out < sizeof(header) ||
      !std::equal(header, header + 5, data.begin()))
    return "Damaged terrain file or incompatible version.";
  auto dimension = [&](int offset) { return data[offset] | (data[offset + 1] << 8); };
  const int width = dimension(5);
  if ((width != 64 && width != 128 && width != 256) || dimension(7) != CellsHigh ||
      dimension(9) != width || stream.total_out != sizeof(header) + width * CellsHigh * width)
    return "Unsupported terrain dimensions or incorrect grid length.";
  const auto ids = std::span(data).subspan(sizeof(header), stream.total_out - sizeof(header));
  if (!valid(ids))
    return "Terrain needs valid materials, solid ground and air.";
  if (width == CellsAcross) {
    map.assign(ids.begin(), ids.end());
    return {};
  }

  // Sample column centers. Never interpolate material IDs or change altitude.
  auto source = [width](int i) { return (2 * i + 1) * width / (2 * CellsAcross); };
  std::vector<uint8_t> fitted(cells);
  for (int z = 0; z < CellsAcross; ++z)
    for (int y = 0; y < CellsHigh; ++y)
      for (int x = 0; x < CellsAcross; ++x)
        fitted[x + CellsAcross * (y + CellsHigh * z)] =
            ids[source(x) + width * (y + CellsHigh * source(z))];
  if (!valid(fitted))
    return "No usable terrain remains at this grid resolution.";
  map.swap(fitted);
  return {};
}

std::string save(const std::string& path, std::span<const uint8_t> map) {
  if (map.size() != cells || !valid(map))
    return "Invalid terrain grid.";
  // Finish and close the gzip stream before replacing a previous save.
  std::string temp = path + ".XXXXXX";
  int fd = mkstemp(temp.data());
  if (fd < 0)
    return "Could not create a terrain file in this folder.";
  gzFile file = gzdopen(fd, "wb9");
  if (file) {
    bool written = gzwrite(file, header, sizeof(header)) == int(sizeof(header)) &&
                   gzwrite(file, map.data(), cells) == int(cells);
    if (gzclose(file) == Z_OK && written && std::rename(temp.c_str(), path.c_str()) == 0)
      return {};
  } else {
    close(fd);
  }
  std::remove(temp.c_str());
  return "Could not save the terrain file.";
}
}
