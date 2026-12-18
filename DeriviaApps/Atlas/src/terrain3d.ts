import type { LowPolyTerrainView, LowPolyTriangle, Vec } from "./model.ts";

export type TerrainColorMode = "elevation" | "lithology" | "ore" | "biome";

const BIOME_COLORS: [number, number, number][] = [
  [230, 245, 255],
  [146, 162, 134],
  [56, 98, 76],
  [42, 118, 72],
  [82, 146, 82],
  [168, 178, 98],
  [146, 152, 84],
  [216, 186, 122],
  [182, 174, 78],
  [32, 126, 58],
  [46, 148, 178],
  [18, 66, 118],
];

const LITHOLOGY_COLORS: Record<string, [number, number, number]> = {
  SedimentaryFelsic: [214, 190, 126],
  Granitic: [228, 152, 138],
  MetamorphicGneiss: [148, 132, 194],
  Basaltic: [78, 88, 104],
  Gabbroic: [98, 108, 124],
  HydrothermalVeinRock: [224, 184, 78],
  CarbonatePlatform: [224, 218, 182],
  ImpactBreccia: [150, 122, 108],
};

const DEPOSIT_COLORS: Record<string, [number, number, number]> = {
  UnenrichedHost: [78, 92, 104],
  PorphyryCu: [242, 140, 56],
  HydrothermalVein: [255, 210, 88],
  MagmaticNiCu: [78, 204, 184],
  PegmatiteRareMetal: [214, 122, 234],
  PlacerConcentration: [120, 182, 235],
};

function elevationColor(
  z: number,
  minZ: number,
  maxZ: number,
  isWater: boolean,
  isIce: boolean,
): [number, number, number] {
  if (isWater) return [36, 104, 156];
  if (isIce) return [226, 244, 255];
  const t = Math.max(0, Math.min(1, (z - minZ) / Math.max(1, maxZ - minZ)));
  if (t < 0.35) {
    const u = t / 0.35;
    return [
      Math.round(78 + (166 - 78) * u),
      Math.round(138 + (176 - 138) * u),
      Math.round(92 + (108 - 92) * u),
    ];
  }
  if (t < 0.72) {
    const u = (t - 0.35) / 0.37;
    return [
      Math.round(166 + (162 - 166) * u),
      Math.round(176 + (108 - 176) * u),
      Math.round(108 + (74 - 108) * u),
    ];
  }
  const u = (t - 0.72) / 0.28;
  return [
    Math.round(162 + (242 - 162) * u),
    Math.round(108 + (234 - 108) * u),
    Math.round(74 + (220 - 74) * u),
  ];
}

function triangleBaseColor(
  tri: LowPolyTriangle,
  cz: number,
  minZ: number,
  maxZ: number,
  mode: TerrainColorMode,
): [number, number, number] {
  if (mode === "lithology") {
    if (tri.isWater) return [34, 94, 144];
    if (tri.isIce) return [220, 240, 252];
    const base = LITHOLOGY_COLORS[tri.lithology] ?? [150, 150, 150];
    return tri.isOutcrop
      ? [
          Math.min(255, base[0] + 18),
          Math.min(255, base[1] + 16),
          Math.min(255, base[2] + 10),
        ]
      : base;
  }
  if (mode === "ore") {
    if (tri.deposit !== "UnenrichedHost")
      return DEPOSIT_COLORS[tri.deposit] ?? [240, 180, 70];
    if (tri.isWater) return [32, 72, 106];
    if (tri.isIce) return [192, 214, 232];
    return LITHOLOGY_COLORS[tri.lithology]
      ? [
          Math.round(LITHOLOGY_COLORS[tri.lithology][0] * 0.52),
          Math.round(LITHOLOGY_COLORS[tri.lithology][1] * 0.52),
          Math.round(LITHOLOGY_COLORS[tri.lithology][2] * 0.52),
        ]
      : [88, 98, 108];
  }
  if (mode === "biome") {
    if (tri.isWaterfall) return [214, 245, 255];
    if (tri.isRiver) return [76, 168, 232];
    if (tri.isBeach) return [232, 216, 156];
    if (tri.isCoastalCliff) return [139, 122, 107];
    if (tri.isAlluvialFan) return [158, 184, 120];
    return BIOME_COLORS[tri.biomeId] ?? [120, 140, 110];
  }
  if (tri.isWaterfall) return [205, 240, 255];
  if (tri.isRiver) return [64, 148, 212];
  return elevationColor(cz, minZ, maxZ, tri.isWater, tri.isIce);
}

export class LowPolyView {
  canvas: HTMLCanvasElement;
  yaw = -0.68;
  pitch = 0.62;
  zoom = 1.05;
  exaggeration = 4;
  mode: TerrainColorMode = "elevation";
  terrain?: LowPolyTerrainView;

  constructor(canvas: HTMLCanvasElement) {
    this.canvas = canvas;
    let drag: { x: number; y: number; yaw: number; pitch: number } | undefined;
    canvas.onpointerdown = (e) => {
      canvas.setPointerCapture(e.pointerId);
      drag = { x: e.clientX, y: e.clientY, yaw: this.yaw, pitch: this.pitch };
    };
    canvas.onpointermove = (e) => {
      if (!drag) return;
      this.yaw = drag.yaw + (e.clientX - drag.x) * 0.01;
      this.pitch = Math.max(
        0.18,
        Math.min(1.42, drag.pitch + (e.clientY - drag.y) * 0.01),
      );
      this.draw();
    };
    canvas.onpointerup = () => {
      drag = undefined;
    };
    canvas.onpointercancel = () => {
      drag = undefined;
    };
    canvas.onwheel = (e) => {
      e.preventDefault();
      this.zoom = Math.max(
        0.55,
        Math.min(2.6, this.zoom * Math.exp(-e.deltaY * 0.001)),
      );
      this.draw();
    };
  }

  setData(
    terrain: LowPolyTerrainView,
    mode: TerrainColorMode,
    exaggeration: number,
  ) {
    this.terrain = terrain;
    this.mode = mode;
    this.exaggeration = exaggeration;
    this.draw();
  }

  draw() {
    const t = this.terrain;
    const c = this.canvas;
    if (!t || !c.isConnected) return;
    const w = c.clientWidth || 300;
    const h = c.clientHeight || 220;
    const ratio = Math.min(devicePixelRatio || 1, 2);
    c.width = w * ratio;
    c.height = h * ratio;
    const ctx = c.getContext("2d");
    if (!ctx) return;
    ctx.scale(ratio, ratio);

    ctx.fillStyle = "#08141e";
    ctx.fillRect(0, 0, w, h);

    let minE = Infinity,
      maxE = -Infinity,
      minN = Infinity,
      maxN = -Infinity,
      minZ = Infinity,
      maxZ = -Infinity;
    for (const v of t.vertices) {
      minE = Math.min(minE, v.eastMeters);
      maxE = Math.max(maxE, v.eastMeters);
      minN = Math.min(minN, v.northMeters);
      maxN = Math.max(maxN, v.northMeters);
      minZ = Math.min(minZ, v.elevationMeters);
      maxZ = Math.max(maxZ, v.elevationMeters);
    }
    const cx = 0.5 * (minE + maxE);
    const cy = 0.5 * (minN + maxN);
    const cz = 0.5 * (minZ + maxZ);
    const spanXY = Math.max(1, maxE - minE, maxN - minN);
    const invSpan = 1 / spanXY;

    const cosY = Math.cos(this.yaw),
      sinY = Math.sin(this.yaw);
    const cosP = Math.cos(this.pitch),
      sinP = Math.sin(this.pitch);
    const scalePx = 0.72 * Math.min(w, h) * this.zoom;

    const projVerts = t.vertices.map((v) => {
      const x = (v.eastMeters - cx) * invSpan;
      const y = (v.northMeters - cy) * invSpan;
      const z = (v.elevationMeters - cz) * invSpan * this.exaggeration;
      const rx = cosY * x - sinY * y;
      const ry = sinY * x + cosY * y;
      const py = cosP * z - sinP * ry;
      const depth = cosP * ry + sinP * z;
      return {
        sx: w * 0.5 + rx * scalePx,
        sy: h * 0.52 - py * scalePx,
        depth,
        zRaw: v.elevationMeters,
      };
    });

    const light: Vec = [0.46, 0.34, 0.82];
    const lightLen = Math.hypot(...light);
    const lx = light[0] / lightLen,
      ly = light[1] / lightLen,
      lz = light[2] / lightLen;

    const sorted = t.triangles
      .map((tri) => {
        const a = projVerts[tri.v0],
          b = projVerts[tri.v1],
          d = projVerts[tri.v2];
        return {
          tri,
          a,
          b,
          d,
          depth: (a.depth + b.depth + d.depth) / 3,
          zMid: (a.zRaw + b.zRaw + d.zRaw) / 3,
        };
      })
      .sort((u, v) => v.depth - u.depth);

    for (const face of sorted) {
      const nx = face.tri.normal[0],
        ny = face.tri.normal[1],
        nz = face.tri.normal[2];
      const lambert = Math.max(0, nx * lx + ny * ly + nz * lz);
      const shade = 0.34 + 0.66 * lambert;
      const rgb = triangleBaseColor(face.tri, face.zMid, minZ, maxZ, this.mode);
      const r = Math.min(255, Math.round(rgb[0] * shade));
      const g = Math.min(255, Math.round(rgb[1] * shade));
      const b = Math.min(255, Math.round(rgb[2] * shade));
      const fill = `rgb(${r},${g},${b})`;

      ctx.beginPath();
      ctx.moveTo(face.a.sx, face.a.sy);
      ctx.lineTo(face.b.sx, face.b.sy);
      ctx.lineTo(face.d.sx, face.d.sy);
      ctx.closePath();
      ctx.fillStyle = fill;
      ctx.fill();
      ctx.lineWidth = face.tri.isPlateBoundary ? 0.9 : 0.45;
      ctx.strokeStyle = face.tri.isPlateBoundary ? "#f5d782aa" : fill;
      ctx.stroke();
    }
  }
}
