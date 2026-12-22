#include "DeriviaCore/WorldGen/PlanetAtlas.hpp"
#include "DeriviaCore/Math/Noise.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <thread>

namespace Derivia::WorldGen
{
namespace
{
inline double SmoothStepD(double e0, double e1, double x) noexcept
{
  const double d = e1 - e0;
  if (std::abs(d) < 1e-12)
    return (x >= e1) ? 1.0 : 0.0;
  const double t = std::clamp((x - e0) / d, 0.0, 1.0);
  return t * t * (3.0 - 2.0 * t);
}

inline void CubicBSplineWeights(double t, double w[4]) noexcept
{
  const double omt = 1.0 - t;
  const double t2 = t * t;
  const double t3 = t2 * t;
  w[0] = (omt * omt * omt) / 6.0;
  w[1] = (3.0 * t3 - 6.0 * t2 + 4.0) / 6.0;
  w[2] = (-3.0 * t3 + 3.0 * t2 + 3.0 * t + 1.0) / 6.0;
  w[3] = t3 / 6.0;
}

inline RgbFloat LerpRgb(RgbFloat a, RgbFloat b, float t) noexcept
{
  t = std::clamp(t, 0.0f, 1.0f);
  return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
}

template <typename ProjectFn, typename WritePixelFn>
void BakePlanetaryRiversToMap(const Math::SurfaceGrid& grid,
                              const std::vector<RiverLink>& rivers,
                              int w,
                              int h,
                              const std::vector<GlobePointSample>& samples,
                              ProjectFn&& projectDirToPx,
                              WritePixelFn&& writeRiverPixel)
{
  if (rivers.empty() || w <= 0 || h <= 0)
    return;

  std::vector<int> drawOrder(rivers.size());
  for (size_t i = 0; i < rivers.size(); ++i)
    drawOrder[i] = static_cast<int>(i);
  std::sort(drawOrder.begin(),
            drawOrder.end(),
            [&](int a, int b)
            {
              if (rivers[a].strahlerOrder != rivers[b].strahlerOrder)
                return rivers[a].strahlerOrder < rivers[b].strahlerOrder;
              return rivers[a].discharge < rivers[b].discharge;
            });

  const int nCells = grid.Size();
  const int minAtlasOrder = (nCells >= 12000) ? 3 : 2;
  const Math::FractalParameters meanderP{ .octaves = 2, .frequency = 1.0, .lacunarity = 2.0, .gain = 0.5, .ridgePower = 2.0, .basis = Math::NoiseBasis::Simplex };

  const size_t nPix = static_cast<size_t>(w) * static_cast<size_t>(h);
  std::vector<float> maxWater(nPix, 0.0f);
  std::vector<float> maxGreen(nPix, 0.0f);

  for (int ri : drawOrder)
  {
    const auto& rv = rivers[ri];
    if (rv.strahlerOrder < minAtlasOrder)
      continue;
    if (rv.fromCell < 0 || rv.fromCell >= nCells || rv.toCell < 0 || rv.toCell >= nCells)
      continue;

    const Math::Vec p1 = grid.Center(rv.fromCell).normalized();
    const Math::Vec p2 = grid.Center(rv.toCell).normalized();
    const Math::Vec p0 = (rv.prevCell >= 0 && rv.prevCell < nCells) ? grid.Center(rv.prevCell).normalized() : (2.0 * p1 - p2).normalized();
    const Math::Vec p3 = (rv.nextCell >= 0 && rv.nextCell < nCells) ? grid.Center(rv.nextCell).normalized() : (2.0 * p2 - p1).normalized();
    const double segArc = std::acos(std::clamp(p1.dot(p2), -1.0, 1.0));
    const Math::Vec segNormal = p1.cross(p2).squaredNorm() > 1e-12 ? p1.cross(p2).normalized() : Math::Vec(0.0, 0.0, 1.0);

    const float ordBoost = static_cast<float>(std::max(0, rv.strahlerOrder - minAtlasOrder));
    const float logQ = static_cast<float>(std::clamp(std::log10(std::max(80.0, rv.discharge)) - 2.2, 0.0, 3.8));
    const float baseChannelR = std::clamp(0.42f + ordBoost * 0.28f + logQ * 0.14f, 0.42f, 1.45f) * (static_cast<float>(w) / 1536.0f);
    const float alluvialR = baseChannelR * 2.4f + 0.9f;

    const int steps = std::clamp(static_cast<int>(segArc * w / 1.4), 12, 64);
    for (int s = 0; s <= steps; ++s)
    {
      const double t = static_cast<double>(s) / static_cast<double>(steps);
      const double t2 = t * t;
      const double t3 = t2 * t;
      Math::Vec dir = 0.5 * ((2.0 * p1) + (-p0 + p2) * t + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2 + (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3);
      if (dir.squaredNorm() < 1e-10)
        continue;
      dir.normalize();

      const double mEnv = std::sin(t * std::numbers::pi);
      const double mNoise = Math::Fbm3D(dir * 38.0, 0x51A7BEEFULL, meanderP);
      dir = (dir + segNormal * (mEnv * segArc * 0.34 * mNoise)).normalized();

      double fpx = 0.0, fpy = 0.0;
      if (!projectDirToPx(dir, fpx, fpy))
        continue;

      const float headFade = rv.isHeadwater ? static_cast<float>(SmoothStepD(0.0, 0.40, t)) : 1.0f;
      const float deltaBoost = rv.isDeltaMouth ? (1.0f + 0.45f * static_cast<float>(t)) : 1.0f;
      const float chanR = baseChannelR * (0.40f + 0.60f * headFade) * deltaBoost;
      const float greenR = alluvialR * headFade;
      const int rad = static_cast<int>(std::ceil(greenR)) + 1;
      const int cx = static_cast<int>(std::floor(fpx));
      const int cy = static_cast<int>(std::floor(fpy));

      for (int dy = -rad; dy <= rad; ++dy)
      {
        const int py = cy + dy;
        if (py < 0 || py >= h)
          continue;
        for (int dx = -rad; dx <= rad; ++dx)
        {
          int px = (cx + dx) % w;
          if (px < 0)
            px += w;
          const size_t idx = static_cast<size_t>(py) * w + px;
          const auto& gp = samples[idx];
          if (gp.elevM < 2.0 || gp.iceFrac > 0.65)
            continue;
          const float dist = std::hypot(static_cast<float>(cx + dx) + 0.5f - static_cast<float>(fpx), static_cast<float>(py) + 0.5f - static_cast<float>(fpy));
          if (dist > greenR)
            continue;
          const double pet = 0.28 + 0.072 * std::max(0.0, gp.tempC + 4.5);
          const float aridity = static_cast<float>(SmoothStepD(0.65, 0.20, gp.precipM / std::max(0.12, pet)));
          const float greenAlpha = std::clamp(1.0f - dist / std::max(0.5f, greenR), 0.0f, 1.0f) * 0.34f * aridity * headFade;
          const float waterAlpha =
            (dist <= chanR + 0.55f) ? std::clamp(1.0f - std::max(0.0f, dist - chanR * 0.45f) / std::max(0.45f, chanR * 0.55f + 0.55f), 0.0f, 1.0f) * 0.92f : 0.0f;
          if (greenAlpha > maxGreen[idx])
            maxGreen[idx] = greenAlpha;
          if (waterAlpha > maxWater[idx])
            maxWater[idx] = waterAlpha;
        }
      }
    }
  }

  for (size_t idx = 0; idx < nPix; ++idx)
  {
    if (maxWater[idx] > 0.005f || maxGreen[idx] > 0.005f)
      writeRiverPixel(idx, maxWater[idx], maxGreen[idx]);
  }
}
} // namespace

const char* ClassifyMarineZone(const Geo::CellSurface& cs) noexcept
{
  if (cs.trenchStrength >= 0.25 || cs.elevationMeters <= -5800.0)
    return "subduction_trench";
  if (cs.elevationMeters >= -320.0 || cs.passiveMarginScore >= 0.40)
    return "continental_shelf";
  if (cs.divergentStrength >= 0.28)
    return "mid_ocean_ridge";
  return "abyssal_basin";
}

RgbFloat BiomeAtlasColor(Geo::BiomeClass b, bool isOcean, double elevM) noexcept
{
  if (isOcean)
  {
    const float t = static_cast<float>(std::clamp(-elevM / 5200.0, 0.0, 1.0));
    return { 0.14f * (1.0f - t) + 0.04f * t, 0.48f * (1.0f - t) + 0.16f * t, 0.72f * (1.0f - t) + 0.34f * t };
  }
  switch (b)
  {
    case Geo::BiomeClass::IceSheet: return { 0.90f, 0.94f, 0.99f };
    case Geo::BiomeClass::PolarTundra: return { 0.64f, 0.71f, 0.66f };
    case Geo::BiomeClass::BorealTaiga: return { 0.24f, 0.43f, 0.34f };
    case Geo::BiomeClass::TemperateRainforest: return { 0.18f, 0.50f, 0.32f };
    case Geo::BiomeClass::TemperateForest: return { 0.29f, 0.57f, 0.31f };
    case Geo::BiomeClass::TemperateSteppe: return { 0.58f, 0.63f, 0.36f };
    case Geo::BiomeClass::MediterraneanScrub: return { 0.61f, 0.56f, 0.34f };
    case Geo::BiomeClass::SubtropicalDesert: return { 0.81f, 0.67f, 0.43f };
    case Geo::BiomeClass::TropicalSavanna: return { 0.67f, 0.62f, 0.29f };
    case Geo::BiomeClass::TropicalRainforest: return { 0.13f, 0.45f, 0.24f };
    case Geo::BiomeClass::CoastalShelf: return { 0.32f, 0.68f, 0.76f };
    case Geo::BiomeClass::DeepOcean: return { 0.06f, 0.20f, 0.42f };
  }
  return { 0.36f, 0.54f, 0.34f };
}

std::shared_ptr<SphericalSplineGrid> BuildSphericalSplineGrid(const Math::SurfaceGrid& grid,
                                                              const Geo::PlanetarySurface& surface,
                                                              const std::vector<Geo::BiosphereCellState>* bioCells,
                                                              bool hasEras,
                                                              const Geo::BiomeCatalog& bioCat,
                                                              std::uint64_t planetKey,
                                                              const PlanetDerivedData* derived,
                                                              const WorldGenCatalogs* wg)
{
  auto sg = std::make_shared<SphericalSplineGrid>();
  sg->planetKey = planetKey;
  sg->w = 480;
  sg->h = 240;
  const int total = sg->w * sg->h;
  sg->elevM.resize(total);
  sg->tempC.resize(total);
  sg->precipM.resize(total);
  sg->iceM.resize(total);
  sg->mineralIdx.resize(total);
  sg->biomeR.resize(total);
  sg->biomeG.resize(total);
  sg->biomeB.resize(total);
  sg->convStr.resize(total);
  sg->divStr.resize(total);
  sg->trenchStr.resize(total);
  sg->passiveMargin.resize(total);
  sg->lakeDepthM.resize(total);
  sg->strikeX.resize(total);
  sg->strikeY.resize(total);
  sg->strikeZ.resize(total);
  sg->motionX.resize(total);
  sg->motionY.resize(total);
  sg->motionZ.resize(total);

  const auto& cells = surface.cells;
  const int nCells = grid.Size();
  std::vector<float> cellBioR(nCells), cellBioG(nCells), cellBioB(nCells), cellMin(nCells);
  const bool hasSolvedBiomes = (derived && wg && static_cast<int>(derived->cellBiomePrimary.size()) == nCells && !wg->biomes.empty());
  for (int c = 0; c < nCells; ++c)
  {
    const auto& cs = cells[c];
    bool setFromWg = false;
    if (hasSolvedBiomes)
    {
      const int bIdx = derived->cellBiomePrimary[c];
      if (bIdx >= 0 && bIdx < static_cast<int>(wg->biomes.size()))
      {
        const auto& bdef = wg->biomes[bIdx];
        cellBioR[c] = bdef.surfaceR;
        cellBioG[c] = bdef.surfaceG;
        cellBioB[c] = bdef.surfaceB;
        setFromWg = true;
      }
    }
    if (!setFromWg)
    {
      Geo::BiomeClass bc = Geo::BiomeClass::TemperateForest;
      if (hasEras && bioCells && c < static_cast<int>(bioCells->size()))
      {
        if (const auto* br = bioCat.Find((*bioCells)[c].biomeId))
          bc = br->legacyClass;
      }
      const RgbFloat bcol = BiomeAtlasColor(bc, cs.waterDepthMeters > 0.0, cs.elevationMeters);
      cellBioR[c] = bcol.r;
      cellBioG[c] = bcol.g;
      cellBioB[c] = bcol.b;
    }
    cellMin[c] = static_cast<float>(std::clamp((cs.elevationMeters / 4500.0) * 0.65 + (cs.oceanFraction < 0.25 ? 0.35 : 0.10), 0.0, 1.0));
  }

  const double meanSpacing = std::sqrt(4.0 * std::numbers::pi / static_cast<double>(std::max(1, nCells)));
  const double supportRad = 2.25 * meanSpacing;

  const unsigned int nThreads = std::min(8u, std::max(1u, std::thread::hardware_concurrency()));
  std::vector<std::thread> workers;
  workers.reserve(nThreads);
  for (unsigned int tid = 0; tid < nThreads; ++tid)
  {
    const int y0 = static_cast<int>((static_cast<size_t>(sg->h) * tid) / nThreads);
    const int y1 = static_cast<int>((static_cast<size_t>(sg->h) * (tid + 1)) / nThreads);
    workers.emplace_back(
      [&, y0, y1]()
      {
        int seen[48];
        for (int gy = y0; gy < y1; ++gy)
        {
          const double lat = (0.5 - (gy + 0.5) / sg->h) * std::numbers::pi;
          const double cl = std::cos(lat);
          const double sl = std::sin(lat);
          for (int gx = 0; gx < sg->w; ++gx)
          {
            const double lon = ((gx + 0.5) / sg->w * 2.0 - 1.0) * std::numbers::pi;
            const Math::Vec dir(cl * std::cos(lon), cl * std::sin(lon), sl);
            const int home = grid.Locate(dir);

            int seenCount = 0;
            auto addUnique = [&](int cid)
            {
              if (cid < 0 || cid >= nCells || seenCount >= 48)
                return;
              for (int k = 0; k < seenCount; ++k)
                if (seen[k] == cid)
                  return;
              seen[seenCount++] = cid;
            };
            addUnique(home);
            for (int nb : grid.Neighbors(home))
            {
              addUnique(nb);
              for (int nb2 : grid.Neighbors(nb))
                addUnique(nb2);
            }

            double wSum = 0.0, eSum = 0.0, tSum = 0.0, pSum = 0.0, iSum = 0.0, mSum = 0.0;
            double rSum = 0.0, gSum = 0.0, bSum = 0.0;
            double convSum = 0.0, divSum = 0.0, trSum = 0.0, passSum = 0.0, lkSum = 0.0;
            double sxSum = 0.0, sySum = 0.0, szSum = 0.0;
            double mxSum = 0.0, mySum = 0.0, mzSum = 0.0;
            const auto& refStrike = cells[home].tectonicStrikeDir;
            const auto& refMotion = cells[home].tectonicMotionDir;
            for (int k = 0; k < seenCount; ++k)
            {
              const int cid = seen[k];
              const double arc = std::acos(std::clamp(dir.dot(grid.Center(cid)), -1.0, 1.0));
              if (arc >= supportRad)
                continue;
              const double r = arc / supportRad;
              const double omr = 1.0 - r;
              const double omr2 = omr * omr;
              const double w = omr2 * omr2 * (4.0 * r + 1.0);
              const auto& cs = cells[cid];
              wSum += w;
              eSum += w * cs.elevationMeters;
              tSum += w * cs.temperatureC;
              pSum += w * cs.precipitationMetersYr;
              iSum += w * cs.iceThicknessMeters;
              mSum += w * cellMin[cid];
              rSum += w * cellBioR[cid];
              gSum += w * cellBioG[cid];
              bSum += w * cellBioB[cid];
              convSum += w * cs.convergentStrength;
              divSum += w * cs.divergentStrength;
              trSum += w * cs.trenchStrength;
              passSum += w * cs.passiveMarginScore;
              lkSum += w * cs.lakeDepthMeters;
              const double sSign = (cs.tectonicStrikeDir.dot(refStrike) < 0.0) ? -1.0 : 1.0;
              const double mSign = (cs.tectonicMotionDir.dot(refMotion) < 0.0) ? -1.0 : 1.0;
              sxSum += w * sSign * cs.tectonicStrikeDir.x();
              sySum += w * sSign * cs.tectonicStrikeDir.y();
              szSum += w * sSign * cs.tectonicStrikeDir.z();
              mxSum += w * mSign * cs.tectonicMotionDir.x();
              mySum += w * mSign * cs.tectonicMotionDir.y();
              mzSum += w * mSign * cs.tectonicMotionDir.z();
            }

            const int idx = gy * sg->w + gx;
            if (wSum > 1e-12)
            {
              const double invW = 1.0 / wSum;
              sg->elevM[idx] = static_cast<float>(eSum * invW);
              sg->tempC[idx] = static_cast<float>(tSum * invW);
              sg->precipM[idx] = static_cast<float>(pSum * invW);
              sg->iceM[idx] = static_cast<float>(iSum * invW);
              sg->mineralIdx[idx] = static_cast<float>(mSum * invW);
              sg->biomeR[idx] = static_cast<float>(rSum * invW);
              sg->biomeG[idx] = static_cast<float>(gSum * invW);
              sg->biomeB[idx] = static_cast<float>(bSum * invW);
              sg->convStr[idx] = static_cast<float>(convSum * invW);
              sg->divStr[idx] = static_cast<float>(divSum * invW);
              sg->trenchStr[idx] = static_cast<float>(trSum * invW);
              sg->passiveMargin[idx] = static_cast<float>(passSum * invW);
              sg->lakeDepthM[idx] = static_cast<float>(lkSum * invW);
              sg->strikeX[idx] = static_cast<float>(sxSum * invW);
              sg->strikeY[idx] = static_cast<float>(sySum * invW);
              sg->strikeZ[idx] = static_cast<float>(szSum * invW);
              sg->motionX[idx] = static_cast<float>(mxSum * invW);
              sg->motionY[idx] = static_cast<float>(mySum * invW);
              sg->motionZ[idx] = static_cast<float>(mzSum * invW);
            }
            else
            {
              const auto& cs = cells[home];
              sg->elevM[idx] = static_cast<float>(cs.elevationMeters);
              sg->tempC[idx] = static_cast<float>(cs.temperatureC);
              sg->precipM[idx] = static_cast<float>(cs.precipitationMetersYr);
              sg->iceM[idx] = static_cast<float>(cs.iceThicknessMeters);
              sg->mineralIdx[idx] = cellMin[home];
              sg->biomeR[idx] = cellBioR[home];
              sg->biomeG[idx] = cellBioG[home];
              sg->biomeB[idx] = cellBioB[home];
              sg->convStr[idx] = static_cast<float>(cs.convergentStrength);
              sg->divStr[idx] = static_cast<float>(cs.divergentStrength);
              sg->trenchStr[idx] = static_cast<float>(cs.trenchStrength);
              sg->passiveMargin[idx] = static_cast<float>(cs.passiveMarginScore);
              sg->lakeDepthM[idx] = static_cast<float>(cs.lakeDepthMeters);
              sg->strikeX[idx] = static_cast<float>(cs.tectonicStrikeDir.x());
              sg->strikeY[idx] = static_cast<float>(cs.tectonicStrikeDir.y());
              sg->strikeZ[idx] = static_cast<float>(cs.tectonicStrikeDir.z());
              sg->motionX[idx] = static_cast<float>(cs.tectonicMotionDir.x());
              sg->motionY[idx] = static_cast<float>(cs.tectonicMotionDir.y());
              sg->motionZ[idx] = static_cast<float>(cs.tectonicMotionDir.z());
            }
          }
        }
      });
  }
  for (auto& th : workers)
    th.join();
  return sg;
}

MacroSplineSample SampleMacroCubicBSpline(const SphericalSplineGrid& sg, double lon, double lat) noexcept
{
  const int W = sg.w;
  const int H = sg.h;
  const double u = (lon / std::numbers::pi + 1.0) * 0.5;
  const double v = 0.5 - lat / std::numbers::pi;
  const double fx = u * W - 0.5;
  const double fy = v * H - 0.5;
  const int ix = static_cast<int>(std::floor(fx));
  const int iy = static_cast<int>(std::floor(fy));
  const double tx = fx - ix;
  const double ty = fy - iy;

  double wx[4], wy[4];
  CubicBSplineWeights(tx, wx);
  CubicBSplineWeights(ty, wy);

  int xs[4], ys[4];
  for (int k = 0; k < 4; ++k)
  {
    int x = (ix - 1 + k) % W;
    if (x < 0)
      x += W;
    xs[k] = x;
    ys[k] = std::clamp(iy - 1 + k, 0, H - 1);
  }

  MacroSplineSample out{};
  double br = 0.0, bg = 0.0, bb = 0.0;
  double sx = 0.0, sy = 0.0, sz = 0.0;
  double mx = 0.0, my = 0.0, mz = 0.0;
  for (int j = 0; j < 4; ++j)
  {
    const int rowOff = ys[j] * W;
    const double wj = wy[j];
    for (int i = 0; i < 4; ++i)
    {
      const double w = wj * wx[i];
      const int idx = rowOff + xs[i];
      out.elevM += w * sg.elevM[idx];
      out.tempC += w * sg.tempC[idx];
      out.precipM += w * sg.precipM[idx];
      out.iceM += w * sg.iceM[idx];
      out.mineralIdx += w * sg.mineralIdx[idx];
      out.convStr += w * sg.convStr[idx];
      out.divStr += w * sg.divStr[idx];
      out.trenchStr += w * sg.trenchStr[idx];
      out.passiveMargin += w * sg.passiveMargin[idx];
      out.lakeDepthM += w * sg.lakeDepthM[idx];
      sx += w * sg.strikeX[idx];
      sy += w * sg.strikeY[idx];
      sz += w * sg.strikeZ[idx];
      mx += w * sg.motionX[idx];
      my += w * sg.motionY[idx];
      mz += w * sg.motionZ[idx];
      br += w * sg.biomeR[idx];
      bg += w * sg.biomeG[idx];
      bb += w * sg.biomeB[idx];
    }
  }
  out.strikeDir = Eigen::Vector3d(sx, sy, sz);
  out.motionDir = Eigen::Vector3d(mx, my, mz);
  out.biomeR = static_cast<float>(std::clamp(br, 0.0, 1.0));
  out.biomeG = static_cast<float>(std::clamp(bg, 0.0, 1.0));
  out.biomeB = static_cast<float>(std::clamp(bb, 0.0, 1.0));
  return out;
}

GlobePointSample SampleGlobeSurfacePoint(const SphericalSplineGrid& sg, double lon, double lat, std::uint64_t seed) noexcept
{
  const MacroSplineSample ms = SampleMacroCubicBSpline(sg, lon, lat);
  const double cl = std::cos(lat);
  const double sl = std::sin(lat);
  const Eigen::Vector3d dir(cl * std::cos(lon), cl * std::sin(lon), sl);

  const Math::FractalParameters warpP{ .octaves = 2, .frequency = 1.0, .lacunarity = 2.0, .gain = 0.5, .ridgePower = 2.0, .basis = Math::NoiseBasis::Simplex };
  const Eigen::Vector3d warp(Math::Fbm3D(dir * 3.6 + Eigen::Vector3d(11.3, 4.7, 2.1), seed ^ 0x1A2B3C4DULL, warpP),
                             Math::Fbm3D(dir * 3.6 + Eigen::Vector3d(-6.2, 13.8, 5.4), seed ^ 0x5E6F7A8BULL, warpP),
                             Math::Fbm3D(dir * 3.6 + Eigen::Vector3d(3.1, -9.5, 14.2), seed ^ 0x9C0D1E2FULL, warpP));
  const Eigen::Vector3d wDir = (dir + warp * 0.042).normalized();

  Eigen::Vector3d strikeT = ms.strikeDir - ms.strikeDir.dot(dir) * dir;
  const double strikeLen = strikeT.norm();
  const bool hasStrike = strikeLen > 0.06;
  if (hasStrike)
    strikeT /= strikeLen;
  const Eigen::Vector3d acrossT = hasStrike ? dir.cross(strikeT).normalized() : Eigen::Vector3d::Zero();

  const Math::FractalParameters coastP{ .octaves = 5, .frequency = 1.0, .lacunarity = 2.08, .gain = 0.52, .ridgePower = 2.0, .basis = Math::NoiseBasis::Simplex };
  const Math::FractalParameters ridgeMacroP{ .octaves = 5, .frequency = 1.0, .lacunarity = 2.12, .gain = 0.52, .ridgePower = 2.2, .basis = Math::NoiseBasis::Simplex };
  const Math::FractalParameters ridgeFineP{ .octaves = 4, .frequency = 1.0, .lacunarity = 2.10, .gain = 0.48, .ridgePower = 2.0, .basis = Math::NoiseBasis::Simplex };

  double elev = ms.elevM;

  const double coastBell = std::exp(-(ms.elevM * ms.elevM) / (860.0 * 860.0));
  const double coastFbm = Math::Fbm3D(wDir * 11.5, seed ^ 0x41C64E6DULL, coastP);
  const double passiveAmp = 1.0 + 0.55 * ms.passiveMargin - 0.35 * ms.trenchStr;
  elev += coastBell * coastFbm * 380.0 * passiveAmp;

  if (elev > -180.0)
  {
    const double landLow = SmoothStepD(-100.0, 260.0, elev);
    const double landHigh = SmoothStepD(160.0, 1750.0, elev);
    const double convBelt = std::clamp(ms.convStr, 0.0, 1.0);
    const double roll = Math::Fbm3D(wDir * 17.0, seed ^ 0x27D4EB2FULL, ridgeFineP);
    elev += landLow * roll * 135.0;

    Eigen::Vector3d mtnCoord = wDir * 9.5;
    if (hasStrike && convBelt > 0.04)
    {
      const double sAcross = wDir.dot(acrossT);
      const double sAlong = wDir.dot(strikeT);
      mtnCoord = wDir * 7.8 + acrossT * (sAcross * 14.0 * convBelt) - strikeT * (sAlong * 2.4 * convBelt);
    }
    const double rMacro = Math::Ridged3D(mtnCoord, seed ^ 0x9E3779B9ULL, ridgeMacroP);
    const double rFine = Math::Ridged3D(dir * 34.0, seed ^ 0x517CC1B7ULL, ridgeFineP);
    const double orogenAmp = (1250.0 + 950.0 * convBelt);
    elev += std::max(landHigh, convBelt * landLow * 0.75) * ((rMacro - 0.36) * orogenAmp + (rFine - 0.40) * 420.0);
  }

  if (elev < 160.0)
  {
    const double seaMask = SmoothStepD(100.0, -1400.0, elev);
    const double divBelt = std::clamp(ms.divStr, 0.0, 1.0);
    const double trBelt = std::clamp(ms.trenchStr, 0.0, 1.0);
    if (hasStrike && divBelt > 0.04)
    {
      const double sAlong = wDir.dot(strikeT) * 52.0;
      const double sSpread = wDir.dot(acrossT) * 9.5;
      const double fracBand = std::sin(sAlong + coastFbm * 2.2) * (0.55 + 0.45 * std::cos(sSpread * 2.4));
      const double ridgeFine = Math::Ridged3D(wDir * 11.0 + acrossT * (wDir.dot(acrossT) * 8.0), seed ^ 0xB5297A4DULL, ridgeFineP);
      elev += seaMask * divBelt * (fracBand * 310.0 + (ridgeFine - 0.45) * 620.0);
    }
    else
    {
      const double abyssFbm = Math::Fbm3D(wDir * 8.5, seed ^ 0xB5297A4DULL, ridgeFineP);
      const double seamounts = std::pow(std::max(0.0, Math::Ridged3D(wDir * 14.0, seed ^ 0xD1B54A32ULL, warpP) - 0.62) / 0.38, 2.2);
      elev += seaMask * (abyssFbm * 380.0 + seamounts * 950.0);
    }
    if (trBelt > 0.05)
      elev -= seaMask * trBelt * 1150.0;
  }

  const double snowPerturb = coastFbm * 1.4;
  const double tempEff = ms.tempC - std::max(0.0, elev) * 0.0056 + snowPerturb;
  const double tempIce = SmoothStepD(-4.2, -9.8, tempEff);
  const double sheetIce = SmoothStepD(28.0, 110.0, ms.iceM);
  const double polarCold = SmoothStepD(-4.5, -10.0, ms.tempC + snowPerturb * 0.6) * SmoothStepD(1.22, 1.40, std::abs(lat));
  const double iceFrac = (elev < 0.0) ? std::clamp(polarCold * 0.88, 0.0, 1.0) : std::clamp(std::max({ tempIce, sheetIce, polarCold * 0.90 }), 0.0, 1.0);
  const double organicLakeDepth = (ms.lakeDepthM > 4.0) ? std::max(0.0, ms.lakeDepthM + coastFbm * 26.0 - 16.0) : 0.0;

  GlobePointSample out{};
  out.elevM = elev;
  out.macroElevM = ms.elevM;
  out.tempC = ms.tempC;
  out.precipM = ms.precipM;
  out.iceFrac = iceFrac;
  out.mineralIdx = ms.mineralIdx;
  out.convStr = ms.convStr;
  out.divStr = ms.divStr;
  out.trenchStr = ms.trenchStr;
  out.passiveMargin = ms.passiveMargin;
  out.lakeDepthM = organicLakeDepth;
  out.biomeR = ms.biomeR;
  out.biomeG = ms.biomeG;
  out.biomeB = ms.biomeB;
  return out;
}

RgbFloat EvaluateGlobeAlbedo(const GlobePointSample& gp, const std::string& mode, float reliefContrast) noexcept
{
  const bool isOcean = gp.elevM < 0.0;
  if (mode == "temperature")
  {
    const float t = static_cast<float>(std::clamp((gp.tempC + 28.0) / 62.0, 0.0, 1.0));
    RgbFloat c = (t < 0.5f) ? LerpRgb({ 0.14f, 0.34f, 0.78f }, { 0.36f, 0.80f, 0.58f }, t * 2.0f) : LerpRgb({ 0.36f, 0.80f, 0.58f }, { 0.94f, 0.28f, 0.14f }, (t - 0.5f) * 2.0f);
    if (isOcean)
      c = LerpRgb(c, { 0.08f, 0.16f, 0.28f }, 0.38f);
    return c;
  }
  if (mode == "precipitation")
  {
    const float p = static_cast<float>(std::clamp(gp.precipM / 3.0, 0.0, 1.0));
    RgbFloat c = (p < 0.5f) ? LerpRgb({ 0.84f, 0.69f, 0.42f }, { 0.42f, 0.72f, 0.54f }, p * 2.0f) : LerpRgb({ 0.42f, 0.72f, 0.54f }, { 0.08f, 0.36f, 0.76f }, (p - 0.5f) * 2.0f);
    if (isOcean)
      c = LerpRgb(c, { 0.07f, 0.18f, 0.32f }, 0.48f);
    return c;
  }
  if (mode == "minerals")
  {
    if (isOcean)
    {
      const float d = static_cast<float>(std::clamp(-gp.elevM / 5500.0, 0.0, 1.0));
      return LerpRgb({ 0.11f, 0.21f, 0.34f }, { 0.04f, 0.09f, 0.18f }, d);
    }
    const float en = static_cast<float>(std::clamp(gp.mineralIdx + std::max(0.0, gp.elevM) / 9000.0 * 0.25, 0.0, 1.0));
    return (en < 0.5f) ? LerpRgb({ 0.24f, 0.31f, 0.36f }, { 0.78f, 0.58f, 0.22f }, en * 2.0f) : LerpRgb({ 0.78f, 0.58f, 0.22f }, { 0.98f, 0.84f, 0.32f }, (en - 0.5f) * 2.0f);
  }

  if (isOcean)
  {
    const double depth = -gp.elevM;
    RgbFloat col;
    if (depth < 240.0)
      col = LerpRgb({ 0.32f, 0.74f, 0.82f }, { 0.16f, 0.55f, 0.73f }, static_cast<float>(depth / 240.0));
    else if (depth < 1500.0)
      col = LerpRgb({ 0.16f, 0.55f, 0.73f }, { 0.09f, 0.36f, 0.61f }, static_cast<float>((depth - 240.0) / 1260.0));
    else if (depth < 4200.0)
      col = LerpRgb({ 0.09f, 0.36f, 0.61f }, { 0.05f, 0.21f, 0.44f }, static_cast<float>((depth - 1500.0) / 2700.0));
    else
      col = LerpRgb({ 0.05f, 0.21f, 0.44f }, { 0.02f, 0.09f, 0.24f }, static_cast<float>(std::clamp((depth - 4200.0) / 3200.0, 0.0, 1.0)));

    const float ridgeGlow = static_cast<float>(std::clamp(gp.divStr * 0.14, 0.0, 0.16));
    const float trenchDark = static_cast<float>(std::clamp(gp.trenchStr * 0.42, 0.0, 0.45));
    const float bMod = std::clamp(1.0f + reliefContrast * 0.22f + ridgeGlow - trenchDark, 0.62f, 1.26f);
    col = { col.r * bMod, col.g * bMod, col.b * bMod };
    if (mode == "biome")
    {
      const RgbFloat marineCol{ gp.biomeR, gp.biomeG, gp.biomeB };
      col = LerpRgb(col, marineCol, 0.78f);
    }
    if (gp.iceFrac > 0.02)
      col = LerpRgb(col, { 0.86f, 0.92f, 0.98f }, static_cast<float>(gp.iceFrac * 0.92));
    return col;
  }

  if (gp.lakeDepthM > 22.0 && gp.iceFrac < 0.72 && gp.elevM < 2600.0)
  {
    const float lakeT = static_cast<float>(SmoothStepD(22.0, 52.0, gp.lakeDepthM));
    const RgbFloat lakeCol = LerpRgb({ 0.22f, 0.58f, 0.74f }, { 0.08f, 0.34f, 0.60f }, lakeT);
    if (lakeT > 0.35f)
      return lakeCol;
  }

  if (mode == "biome")
  {
    RgbFloat col{ gp.biomeR, gp.biomeG, gp.biomeB };
    const float elevRock = static_cast<float>(SmoothStepD(2200.0, 4400.0, gp.elevM));
    col = LerpRgb(col, { 0.52f, 0.49f, 0.46f }, elevRock * 0.45f);
    if (gp.iceFrac > 0.02)
      col = LerpRgb(col, { 0.92f, 0.95f, 0.99f }, static_cast<float>(gp.iceFrac * 0.92));
    return col;
  }

  const double petMYr = 0.28 + 0.072 * std::max(0.0, gp.tempC + 4.5);
  const double aridityIdx = gp.precipM / std::max(0.12, petMYr);
  const float warm = static_cast<float>(std::clamp((gp.tempC + 3.0) / 26.0, 0.0, 1.0));
  const float tropical = static_cast<float>(SmoothStepD(16.0, 24.5, gp.tempC));
  const float boreal = static_cast<float>(SmoothStepD(9.5, 1.5, gp.tempC));

  const float hyperArid = static_cast<float>(SmoothStepD(0.46, 0.16, aridityIdx));
  const float semiArid = static_cast<float>(SmoothStepD(0.80, 0.36, aridityIdx));
  const float humid = static_cast<float>(SmoothStepD(0.72, 1.38, aridityIdx));

  const RgbFloat rainforestEmerald{ 0.08f, 0.30f, 0.14f };
  const RgbFloat temperateForest{ 0.22f, 0.44f, 0.20f };
  const RgbFloat borealTaiga{ 0.15f, 0.29f, 0.21f };
  const RgbFloat tundraLichen{ 0.44f, 0.48f, 0.38f };
  const RgbFloat savannaSteppe{ 0.64f, 0.60f, 0.35f };
  const RgbFloat coldDesertGobi{ 0.74f, 0.65f, 0.46f };
  const RgbFloat saharaGold{ 0.87f, 0.73f, 0.47f };
  const RgbFloat terracottaErg{ 0.79f, 0.54f, 0.33f };

  RgbFloat land = LerpRgb(tundraLichen, temperateForest, warm);
  land = LerpRgb(land, borealTaiga, boreal * (1.0f - semiArid) * 0.78f);
  land = LerpRgb(land, rainforestEmerald, tropical * humid * 0.90f);
  land = LerpRgb(land, savannaSteppe, semiArid * 0.80f);

  const RgbFloat aridTone = LerpRgb(coldDesertGobi, LerpRgb(saharaGold, terracottaErg, std::clamp(reliefContrast * 0.55f + 0.38f, 0.0f, 1.0f)), warm);
  land = LerpRgb(land, aridTone, hyperArid * 0.96f);

  const float plateauW = static_cast<float>(SmoothStepD(780.0, 2250.0, gp.elevM));
  const float alpineW = static_cast<float>(SmoothStepD(1950.0, 3850.0, gp.elevM));
  const float peakSnowW = static_cast<float>(SmoothStepD(3450.0, 4950.0, gp.elevM));

  const RgbFloat uplandOchre = LerpRgb({ 0.56f, 0.48f, 0.32f }, { 0.70f, 0.52f, 0.34f }, semiArid);
  const RgbFloat alpineRock{ 0.44f, 0.41f, 0.38f };
  const RgbFloat snowWhite{ 0.92f, 0.95f, 0.98f };

  land = LerpRgb(land, uplandOchre, plateauW * 0.56f);
  land = LerpRgb(land, alpineRock, alpineW * 0.80f);

  const float ao = std::clamp(1.0f + reliefContrast * 0.13f, 0.85f, 1.13f);
  land = { land.r * ao, land.g * ao, land.b * ao };

  const float finalSnow = std::clamp(std::max(static_cast<float>(gp.iceFrac), peakSnowW), 0.0f, 1.0f);
  if (finalSnow > 0.01f)
    land = LerpRgb(land, snowWhite, finalSnow * 0.95f);
  return land;
}

BakedGlobeAtlas BakePlanetaryGlobeAtlas(const Math::SurfaceGrid& grid,
                                        const SphericalSplineGrid& sg,
                                        const std::vector<RiverLink>& rivers,
                                        double radiusMeters,
                                        std::uint64_t seed,
                                        const std::string& mode,
                                        int texW,
                                        int texH)
{
  BakedGlobeAtlas atlas;
  atlas.width = texW;
  atlas.height = texH;
  const size_t nPix = static_cast<size_t>(texW) * static_cast<size_t>(texH);
  atlas.albedoRgb.resize(nPix * 3);
  atlas.normalRgb.resize(nPix * 3);
  atlas.roughnessL8.resize(nPix);

  std::vector<GlobePointSample> samples(nPix);
  const unsigned int nThreads = std::min(8u, std::max(1u, std::thread::hardware_concurrency()));
  {
    std::vector<std::thread> workers;
    workers.reserve(nThreads);
    for (unsigned int tid = 0; tid < nThreads; ++tid)
    {
      const int y0 = static_cast<int>((static_cast<size_t>(texH) * tid) / nThreads);
      const int y1 = static_cast<int>((static_cast<size_t>(texH) * (tid + 1)) / nThreads);
      workers.emplace_back(
        [&, y0, y1]()
        {
          for (int py = y0; py < y1; ++py)
          {
            const double lat = (0.5 - (py + 0.5) / texH) * std::numbers::pi;
            for (int px = 0; px < texW; ++px)
            {
              const double lon = ((px + 0.5) / texW * 2.0 - 1.0) * std::numbers::pi;
              samples[static_cast<size_t>(py) * texW + px] = SampleGlobeSurfacePoint(sg, lon, lat, seed);
            }
          }
        });
    }
    for (auto& th : workers)
      th.join();
  }

  const double dLon = (2.0 * std::numbers::pi) / static_cast<double>(texW);
  const double dLat = std::numbers::pi / static_cast<double>(texH);
  const double radiusM = std::max(1.0e5, radiusMeters);
  const double dsNorth = radiusM * dLat;

  {
    std::vector<std::thread> workers;
    workers.reserve(nThreads);
    for (unsigned int tid = 0; tid < nThreads; ++tid)
    {
      const int y0 = static_cast<int>((static_cast<size_t>(texH) * tid) / nThreads);
      const int y1 = static_cast<int>((static_cast<size_t>(texH) * (tid + 1)) / nThreads);
      workers.emplace_back(
        [&, y0, y1]()
        {
          for (int py = y0; py < y1; ++py)
          {
            const double lat = (0.5 - (py + 0.5) / texH) * std::numbers::pi;
            const double cosLat = std::max(0.14, std::cos(lat));
            const double dsEast = radiusM * dLon * cosLat;
            const int yN = std::max(0, py - 1);
            const int yS = std::min(texH - 1, py + 1);
            const double poleFade = SmoothStepD(1.54, 1.38, std::abs(lat));

            for (int px = 0; px < texW; ++px)
            {
              const int xW = (px == 0) ? (texW - 1) : (px - 1);
              const int xE = (px + 1 == texW) ? 0 : (px + 1);
              const size_t idx = static_cast<size_t>(py) * texW + px;
              const auto& gp = samples[idx];

              const double eC = gp.elevM;
              const double eW = samples[static_cast<size_t>(py) * texW + xW].elevM;
              const double eE = samples[static_cast<size_t>(py) * texW + xE].elevM;
              const double eN = samples[static_cast<size_t>(yN) * texW + px].elevM;
              const double eS = samples[static_cast<size_t>(yS) * texW + px].elevM;

              const double dhEast = (eE - eW) / (2.0 * dsEast);
              const double dhNorth = (eN - eS) / (2.0 * dsNorth);
              const double laplacian = (eC - 0.25 * (eW + eE + eN + eS));
              const float reliefContrast = static_cast<float>(std::clamp(laplacian / 260.0, -1.0, 1.0));

              const RgbFloat col = EvaluateGlobeAlbedo(gp, mode, reliefContrast);
              atlas.albedoRgb[idx * 3 + 0] = static_cast<std::uint8_t>(std::clamp(col.r * 255.0f, 0.0f, 255.0f));
              atlas.albedoRgb[idx * 3 + 1] = static_cast<std::uint8_t>(std::clamp(col.g * 255.0f, 0.0f, 255.0f));
              atlas.albedoRgb[idx * 3 + 2] = static_cast<std::uint8_t>(std::clamp(col.b * 255.0f, 0.0f, 255.0f));

              const double landNormMask = SmoothStepD(-50.0, 90.0, eC);
              const double gain = (1.6 + 12.4 * landNormMask) * poleFade;
              double nx = -dhEast * gain;
              double ny = -dhNorth * gain;
              double nz = 1.0;
              const double invLen = 1.0 / std::sqrt(nx * nx + ny * ny + nz * nz);
              nx *= invLen;
              ny *= invLen;
              nz *= invLen;

              atlas.normalRgb[idx * 3 + 0] = static_cast<std::uint8_t>(std::clamp((nx * 0.5 + 0.5) * 255.0, 0.0, 255.0));
              atlas.normalRgb[idx * 3 + 1] = static_cast<std::uint8_t>(std::clamp((ny * 0.5 + 0.5) * 255.0, 0.0, 255.0));
              atlas.normalRgb[idx * 3 + 2] = static_cast<std::uint8_t>(std::clamp((nz * 0.5 + 0.5) * 255.0, 0.0, 255.0));

              const bool isLake = (eC >= 0.0 && gp.lakeDepthM > 24.0 && gp.iceFrac < 0.72 && eC < 2600.0);
              float rough = (eC < 0.0) ? 0.48f : (isLake ? 0.42f : 0.88f);
              if (isLake)
              {
                atlas.normalRgb[idx * 3 + 0] = 128;
                atlas.normalRgb[idx * 3 + 1] = 128;
                atlas.normalRgb[idx * 3 + 2] = 255;
              }
              if (gp.iceFrac > 0.02)
                rough = rough + (0.58f - rough) * static_cast<float>(gp.iceFrac);
              atlas.roughnessL8[idx] = static_cast<std::uint8_t>(std::clamp(rough * 255.0f, 0.0f, 255.0f));
            }
          }
        });
    }
    for (auto& th : workers)
      th.join();
  }

  if ((mode == "terrain" || mode == "biome") && !rivers.empty())
  {
    BakePlanetaryRiversToMap(
      grid,
      rivers,
      texW,
      texH,
      samples,
      [&](const Math::Vec& d, double& px, double& py) -> bool
      {
        const double lat = std::asin(std::clamp(d.z(), -1.0, 1.0));
        const double lon = std::atan2(d.y(), d.x());
        px = ((lon / std::numbers::pi + 1.0) * 0.5) * texW;
        py = (0.5 - lat / std::numbers::pi) * texH;
        return py >= 0.0 && py < texH;
      },
      [&](size_t idx, float waterAlpha, float greenAlpha)
      {
        float r = atlas.albedoRgb[idx * 3 + 0] / 255.0f;
        float g = atlas.albedoRgb[idx * 3 + 1] / 255.0f;
        float b = atlas.albedoRgb[idx * 3 + 2] / 255.0f;
        if (greenAlpha > 0.01f && mode == "terrain")
        {
          r = r * (1.0f - greenAlpha) + 0.16f * greenAlpha;
          g = g * (1.0f - greenAlpha) + 0.42f * greenAlpha;
          b = b * (1.0f - greenAlpha) + 0.18f * greenAlpha;
        }
        if (waterAlpha > 0.01f)
        {
          r = r * (1.0f - waterAlpha) + 0.11f * waterAlpha;
          g = g * (1.0f - waterAlpha) + 0.43f * waterAlpha;
          b = b * (1.0f - waterAlpha) + 0.69f * waterAlpha;
          if (waterAlpha > 0.45f)
          {
            atlas.normalRgb[idx * 3 + 0] = 128;
            atlas.normalRgb[idx * 3 + 1] = 128;
            atlas.normalRgb[idx * 3 + 2] = 255;
            atlas.roughnessL8[idx] = static_cast<std::uint8_t>(0.42f * 255.0f);
          }
        }
        atlas.albedoRgb[idx * 3 + 0] = static_cast<std::uint8_t>(std::clamp(r * 255.0f, 0.0f, 255.0f));
        atlas.albedoRgb[idx * 3 + 1] = static_cast<std::uint8_t>(std::clamp(g * 255.0f, 0.0f, 255.0f));
        atlas.albedoRgb[idx * 3 + 2] = static_cast<std::uint8_t>(std::clamp(b * 255.0f, 0.0f, 255.0f));
      });
  }
  return atlas;
}

std::vector<std::uint8_t> RenderPlanetaryMercatorRgba(const Math::SurfaceGrid& grid,
                                                      const SphericalSplineGrid& sg,
                                                      const std::vector<RiverLink>& rivers,
                                                      double radiusMeters,
                                                      std::uint64_t seed,
                                                      const std::string& mode,
                                                      int width,
                                                      int height,
                                                      bool showContours)
{
  const int w = std::clamp(width, 128, 2048);
  const int h = std::clamp(height, 64, 1536);
  const double maxMercY = std::asinh(std::tan(80.0 * std::numbers::pi / 180.0));
  const double radiusM = std::max(1.0e5, radiusMeters);
  const double dLon = (2.0 * std::numbers::pi) / static_cast<double>(w);
  const double dMercY = (2.0 * maxMercY) / static_cast<double>(h);

  std::vector<std::uint8_t> rgba(static_cast<size_t>(w) * static_cast<size_t>(h) * 4, 255);
  std::vector<GlobePointSample> samples(static_cast<size_t>(w) * static_cast<size_t>(h));

  const unsigned int nThreads = std::min(8u, std::max(1u, std::thread::hardware_concurrency()));
  {
    std::vector<std::thread> workers;
    workers.reserve(nThreads);
    for (unsigned int tid = 0; tid < nThreads; ++tid)
    {
      const int y0 = static_cast<int>((static_cast<size_t>(h) * tid) / nThreads);
      const int y1 = static_cast<int>((static_cast<size_t>(h) * (tid + 1)) / nThreads);
      workers.emplace_back(
        [&, y0, y1]()
        {
          for (int py = y0; py < y1; ++py)
          {
            const double v = (py + 0.5) / h;
            const double mercY = (1.0 - v * 2.0) * maxMercY;
            const double lat = std::atan(std::sinh(mercY));
            for (int px = 0; px < w; ++px)
            {
              const double u = (px + 0.5) / w;
              const double lon = (u * 2.0 - 1.0) * std::numbers::pi;
              samples[static_cast<size_t>(py) * w + px] = SampleGlobeSurfacePoint(sg, lon, lat, seed);
            }
          }
        });
    }
    for (auto& th : workers)
      th.join();
  }

  const double sunE = -0.62;
  const double sunN = 0.62;
  const double sunU = 0.48;
  {
    std::vector<std::thread> workers;
    workers.reserve(nThreads);
    for (unsigned int tid = 0; tid < nThreads; ++tid)
    {
      const int y0 = static_cast<int>((static_cast<size_t>(h) * tid) / nThreads);
      const int y1 = static_cast<int>((static_cast<size_t>(h) * (tid + 1)) / nThreads);
      workers.emplace_back(
        [&, y0, y1]()
        {
          for (int py = y0; py < y1; ++py)
          {
            const double v = (py + 0.5) / h;
            const double mercY = (1.0 - v * 2.0) * maxMercY;
            const double lat = std::atan(std::sinh(mercY));
            const double cosLat = std::max(0.16, std::cos(lat));
            const double dsEast = radiusM * cosLat * dLon;
            const double dsNorth = radiusM * cosLat * dMercY;
            const int yN = std::max(0, py - 1);
            const int yS = std::min(h - 1, py + 1);

            for (int px = 0; px < w; ++px)
            {
              const int xW = (px == 0) ? (w - 1) : (px - 1);
              const int xE = (px + 1 == w) ? 0 : (px + 1);
              const size_t idx = static_cast<size_t>(py) * w + px;
              const auto& gp = samples[idx];

              const double eC = gp.elevM;
              const double eW = samples[static_cast<size_t>(py) * w + xW].elevM;
              const double eE = samples[static_cast<size_t>(py) * w + xE].elevM;
              const double eN = samples[static_cast<size_t>(yN) * w + px].elevM;
              const double eS = samples[static_cast<size_t>(yS) * w + px].elevM;

              const double dhEast = (eE - eW) / (2.0 * dsEast);
              const double dhNorth = (eN - eS) / (2.0 * dsNorth);
              const double lap = eC - 0.25 * (eW + eE + eN + eS);
              const float reliefContrast = static_cast<float>(std::clamp(lap / 260.0, -1.0, 1.0));

              RgbFloat col = EvaluateGlobeAlbedo(gp, mode, reliefContrast);
              const double gain = (eC >= 0.0) ? 13.5 : 4.2;
              const double nx = -dhEast * gain;
              const double ny = -dhNorth * gain;
              const double nz = 1.0;
              const double invLen = 1.0 / std::sqrt(nx * nx + ny * ny + nz * nz);
              const double ndotl = (nx * sunE + ny * sunN + nz * sunU) * invLen;
              const double shade = (eC >= 0.0) ? std::clamp(0.64 + ndotl * 0.68, 0.50, 1.26) : std::clamp(0.86 + ndotl * 0.28, 0.78, 1.16);

              const float warmBoost = (eC >= 0.0) ? static_cast<float>(std::clamp((ndotl - sunU) * 0.22, -0.10, 0.12)) : 0.0f;
              float r = col.r * static_cast<float>(shade) + warmBoost * 0.16f;
              float g = col.g * static_cast<float>(shade) + warmBoost * 0.10f;
              float b = col.b * static_cast<float>(shade) - warmBoost * 0.14f;

              if (px + 1 < w && py + 1 < h)
              {
                const double eRight = samples[static_cast<size_t>(py) * w + (px + 1)].elevM;
                const double eDown = samples[static_cast<size_t>(py + 1) * w + px].elevM;
                const bool coast = (eC >= 0.0) != (eRight >= 0.0) || (eC >= 0.0) != (eDown >= 0.0);
                if (coast)
                {
                  r = 0.09f;
                  g = 0.16f;
                  b = 0.24f;
                }
                else if (showContours)
                {
                  const double step = (eC >= 0.0) ? 750.0 : 1500.0;
                  const int band = static_cast<int>(std::floor(eC / step));
                  const bool edge = (static_cast<int>(std::floor(eRight / step)) != band) || (static_cast<int>(std::floor(eDown / step)) != band);
                  if (edge)
                  {
                    const float k = (eC >= 0.0) ? 0.78f : 0.88f;
                    r *= k;
                    g *= k;
                    b *= k;
                  }
                }
              }

              const size_t off = idx * 4;
              rgba[off + 0] = static_cast<std::uint8_t>(std::clamp(r * 255.0f, 0.0f, 255.0f));
              rgba[off + 1] = static_cast<std::uint8_t>(std::clamp(g * 255.0f, 0.0f, 255.0f));
              rgba[off + 2] = static_cast<std::uint8_t>(std::clamp(b * 255.0f, 0.0f, 255.0f));
              rgba[off + 3] = 255;
            }
          }
        });
    }
    for (auto& th : workers)
      th.join();
  }

  if ((mode == "terrain" || mode == "biome") && !rivers.empty())
  {
    const double maxLatRad = 80.0 * std::numbers::pi / 180.0;
    BakePlanetaryRiversToMap(
      grid,
      rivers,
      w,
      h,
      samples,
      [&](const Math::Vec& d, double& px, double& py) -> bool
      {
        const double lat = std::asin(std::clamp(d.z(), -1.0, 1.0));
        if (std::abs(lat) > maxLatRad)
          return false;
        const double lon = std::atan2(d.y(), d.x());
        const double u = (lon / std::numbers::pi + 1.0) * 0.5;
        const double mercY = std::asinh(std::tan(lat));
        const double v = (1.0 - mercY / maxMercY) * 0.5;
        px = u * w;
        py = v * h;
        return py >= 0.0 && py < h;
      },
      [&](size_t idx, float waterAlpha, float greenAlpha)
      {
        const size_t off = idx * 4;
        float r = rgba[off + 0] / 255.0f;
        float g = rgba[off + 1] / 255.0f;
        float b = rgba[off + 2] / 255.0f;
        if (greenAlpha > 0.01f && mode == "terrain")
        {
          r = r * (1.0f - greenAlpha) + 0.16f * greenAlpha;
          g = g * (1.0f - greenAlpha) + 0.42f * greenAlpha;
          b = b * (1.0f - greenAlpha) + 0.18f * greenAlpha;
        }
        if (waterAlpha > 0.01f)
        {
          r = r * (1.0f - waterAlpha) + 0.11f * waterAlpha;
          g = g * (1.0f - waterAlpha) + 0.43f * waterAlpha;
          b = b * (1.0f - waterAlpha) + 0.69f * waterAlpha;
        }
        rgba[off + 0] = static_cast<std::uint8_t>(std::clamp(r * 255.0f, 0.0f, 255.0f));
        rgba[off + 1] = static_cast<std::uint8_t>(std::clamp(g * 255.0f, 0.0f, 255.0f));
        rgba[off + 2] = static_cast<std::uint8_t>(std::clamp(b * 255.0f, 0.0f, 255.0f));
        rgba[off + 3] = 255;
      });
  }
  return rgba;
}
} // namespace Derivia::WorldGen
