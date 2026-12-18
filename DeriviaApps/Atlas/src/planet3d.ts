import type { PlanetLowPolyMesh, Vec } from "./model.ts";

function parseColor(css: string): [number, number, number] {
  if (!css || css === "#49545c") return [90, 102, 112];
  if (css.startsWith("#")) {
    const hex =
      css.length === 4
        ? css[1] + css[1] + css[2] + css[2] + css[3] + css[3]
        : css.slice(1, 7);
    const n = parseInt(hex, 16);
    if (Number.isFinite(n)) return [(n >> 16) & 255, (n >> 8) & 255, n & 255];
  }
  const m = css.match(/\d+(\.\d+)?/g);
  if (m && m.length >= 3) return [+m[0], +m[1], +m[2]];
  return [120, 136, 148];
}

export class PlanetLowPolyView {
  canvas: HTMLCanvasElement;
  yaw = -0.7;
  pitch = 0.25;
  zoom = 1.05;
  exaggeration = 18;
  showOcean = true;
  dayNight = true;
  showAxis = true;
  sunDeclinationDeg = 14;
  sunLongitudeRad = 0.65;
  cityCells: number[] = [];
  selected = 0;
  mesh?: PlanetLowPolyMesh;
  vertexColors: string[] = [];
  isOceanFieldStyle = true;
  private displaced: Vec[] = [];
  private hitTris: {
    x0: number;
    y0: number;
    x1: number;
    y1: number;
    x2: number;
    y2: number;
    a: number;
    b: number;
    c: number;
  }[] = [];
  private dirtyVerts = true;
  private raf = 0;

  constructor(
    canvas: HTMLCanvasElement,
    onPick: (cell: number) => void,
    onHover: (cell: number) => void,
  ) {
    this.canvas = canvas;
    let drag:
      | { x: number; y: number; yaw: number; pitch: number; moved: boolean }
      | undefined;

    const pickAt = (clientX: number, clientY: number) => {
      const rect = canvas.getBoundingClientRect();
      const px = clientX - rect.left;
      const py = clientY - rect.top;
      for (let i = this.hitTris.length - 1; i >= 0; i--) {
        const t = this.hitTris[i];
        const s0 = (t.x1 - t.x0) * (py - t.y0) - (t.y1 - t.y0) * (px - t.x0);
        const s1 = (t.x2 - t.x1) * (py - t.y1) - (t.y2 - t.y1) * (px - t.x1);
        const s2 = (t.x0 - t.x2) * (py - t.y2) - (t.y0 - t.y2) * (px - t.x2);
        const allPos = s0 >= 0 && s1 >= 0 && s2 >= 0;
        const allNeg = s0 <= 0 && s1 <= 0 && s2 <= 0;
        if (!allPos && !allNeg) continue;
        const d0 = (px - t.x0) ** 2 + (py - t.y0) ** 2;
        const d1 = (px - t.x1) ** 2 + (py - t.y1) ** 2;
        const d2 = (px - t.x2) ** 2 + (py - t.y2) ** 2;
        const raw = d0 <= d1 && d0 <= d2 ? t.a : d1 <= d2 ? t.b : t.c;
        return this.mesh ? this.mesh.parentCell[raw] : raw;
      }
      return -1;
    };

    canvas.onpointerdown = (e) => {
      canvas.setPointerCapture(e.pointerId);
      drag = {
        x: e.clientX,
        y: e.clientY,
        yaw: this.yaw,
        pitch: this.pitch,
        moved: false,
      };
    };
    canvas.onpointermove = (e) => {
      if (drag) {
        const dx = e.clientX - drag.x;
        const dy = e.clientY - drag.y;
        if (Math.hypot(dx, dy) > 3) drag.moved = true;
        this.yaw = drag.yaw + dx * 0.008;
        this.pitch = Math.max(-1.45, Math.min(1.45, drag.pitch + dy * 0.008));
        this.request();
        return;
      }
      onHover(pickAt(e.clientX, e.clientY));
    };
    canvas.onpointerup = (e) => {
      if (drag && !drag.moved) {
        const cell = pickAt(e.clientX, e.clientY);
        if (cell >= 0) onPick(cell);
      }
      drag = undefined;
    };
    canvas.onpointercancel = () => {
      drag = undefined;
    };
    canvas.onpointerleave = () => {
      if (!drag) onHover(-1);
    };
    canvas.onwheel = (e) => {
      e.preventDefault();
      this.magnify(Math.exp(-e.deltaY * 0.001));
    };
  }

  setMesh(mesh: PlanetLowPolyMesh) {
    this.mesh = mesh;
    this.dirtyVerts = true;
    this.request();
  }

  setAppearance(
    colors: string[],
    exaggeration: number,
    showOcean: boolean,
    isOceanFieldStyle: boolean,
    selected: number,
    opts?: {
      dayNight?: boolean;
      showAxis?: boolean;
      sunDeclinationDeg?: number;
      cityCells?: number[];
    },
  ) {
    this.vertexColors = colors;
    if (this.exaggeration !== exaggeration || this.showOcean !== showOcean) {
      this.exaggeration = exaggeration;
      this.showOcean = showOcean;
      this.dirtyVerts = true;
    }
    this.isOceanFieldStyle = isOceanFieldStyle;
    this.selected = selected;
    if (opts) {
      if (opts.dayNight !== undefined) this.dayNight = opts.dayNight;
      if (opts.showAxis !== undefined) this.showAxis = opts.showAxis;
      if (opts.sunDeclinationDeg !== undefined)
        this.sunDeclinationDeg = opts.sunDeclinationDeg;
      if (opts.cityCells !== undefined) this.cityCells = opts.cityCells;
    }
    this.request();
  }

  magnify(factor: number) {
    this.zoom = Math.max(0.65, Math.min(3.2, this.zoom * factor));
    this.request();
  }

  focus(cell: number) {
    this.selected = cell;
    const c = this.mesh?.centers[cell];
    if (c) {
      this.yaw = -Math.atan2(c[0], c[1]);
      this.pitch = Math.asin(Math.max(-0.98, Math.min(0.98, c[2])));
    }
    this.request();
  }

  request() {
    if (this.raf || this.canvas.hidden) return;
    this.raf = requestAnimationFrame(() => {
      this.raf = 0;
      this.draw();
    });
  }

  private ensureDisplaced() {
    if (!this.mesh || !this.dirtyVerts) return;
    this.dirtyVerts = false;
    const m = this.mesh;
    this.displaced = new Array(m.centers.length);
    for (let i = 0; i < m.centers.length; i++) {
      const effElev =
        this.showOcean && m.isWater[i] ? 0 : m.elevMeters[i] + m.iceMeters[i];
      const scale = Math.max(
        0.5,
        1 + (this.exaggeration * effElev) / m.radiusMeters,
      );
      const c = m.centers[i];
      // Convert planet axes (X, Y, Z_north) -> screen basis (right=X, up=Z, depth=Y)
      this.displaced[i] = [c[0] * scale, c[2] * scale, c[1] * scale];
    }
  }

  draw() {
    if (!this.mesh || this.canvas.hidden) return;
    this.ensureDisplaced();

    const dpr = Math.min(2, window.devicePixelRatio || 1);
    const rect = this.canvas.getBoundingClientRect();
    const w = Math.max(240, Math.round(rect.width || 640));
    const h = Math.max(240, Math.round(rect.height || 520));
    if (
      this.canvas.width !== Math.round(w * dpr) ||
      this.canvas.height !== Math.round(h * dpr)
    ) {
      this.canvas.width = Math.round(w * dpr);
      this.canvas.height = Math.round(h * dpr);
    }

    const ctx = this.canvas.getContext("2d");
    if (!ctx) return;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, w, h);

    const baseR = Math.min(w, h) * 0.37 * this.zoom;
    const bg = ctx.createRadialGradient(
      w * 0.5,
      h * 0.5,
      baseR * 0.9,
      w * 0.5,
      h * 0.5,
      baseR * 1.28,
    );
    bg.addColorStop(0, "rgba(74, 154, 198, 0.22)");
    bg.addColorStop(1, "rgba(7, 16, 24, 0)");
    ctx.fillStyle = bg;
    ctx.fillRect(0, 0, w, h);

    const cy = Math.cos(this.yaw),
      sy = Math.sin(this.yaw);
    const cp = Math.cos(this.pitch),
      sp = Math.sin(this.pitch);
    const camDist = 3.6;

    const project = (px: number, py: number, pz: number) => {
      const rx = cy * px + sy * pz;
      const rz0 = -sy * px + cy * pz;
      const ry = cp * py - sp * rz0;
      const rz = sp * py + cp * rz0;
      const persp = camDist / (camDist - rz);
      return {
        rx,
        ry,
        rz,
        sx: w * 0.5 + rx * baseR * persp,
        sy: h * 0.5 - ry * baseR * persp,
      };
    };

    const drawGuides = (front: boolean) => {
      if (!this.showAxis) return;
      const steps = 48;
      ctx.lineWidth = 1.1;
      ctx.strokeStyle = front
        ? "rgba(130, 210, 224, 0.42)"
        : "rgba(130, 210, 224, 0.14)";
      ctx.setLineDash([4, 4]);
      for (let k = 0; k < steps; k++) {
        const a0 = (2 * Math.PI * k) / steps;
        const a1 = (2 * Math.PI * (k + 1)) / steps;
        const p0 = project(1.035 * Math.cos(a0), 0, 1.035 * Math.sin(a0));
        const p1 = project(1.035 * Math.cos(a1), 0, 1.035 * Math.sin(a1));
        const isFront = 0.5 * (p0.rz + p1.rz) >= 0;
        if (isFront !== front) continue;
        ctx.beginPath();
        ctx.moveTo(p0.sx, p0.sy);
        ctx.lineTo(p1.sx, p1.sy);
        ctx.stroke();
      }
      ctx.setLineDash([]);

      const pN = project(0, 1.3, 0);
      const pS = project(0, -1.3, 0);
      const pO = project(0, 0, 0);
      const drawHalfAxis = (endP: typeof pN, label: string) => {
        const isFront = endP.rz >= 0;
        if (isFront !== front) return;
        ctx.strokeStyle = isFront
          ? "rgba(255, 199, 115, 0.85)"
          : "rgba(255, 199, 115, 0.25)";
        ctx.lineWidth = 1.8;
        ctx.beginPath();
        ctx.moveTo(pO.sx, pO.sy);
        ctx.lineTo(endP.sx, endP.sy);
        ctx.stroke();

        ctx.fillStyle = label === "N" ? "#57b4ac" : "#d57c66";
        ctx.beginPath();
        ctx.arc(endP.sx, endP.sy, 8.5, 0, Math.PI * 2);
        ctx.fill();
        ctx.fillStyle = "#08131c";
        ctx.font = "bold 10px monospace";
        ctx.textAlign = "center";
        ctx.textBaseline = "middle";
        ctx.fillText(label, endP.sx, endP.sy + 0.5);
      };
      drawHalfAxis(pN, "N");
      drawHalfAxis(pS, "S");
    };

    drawGuides(false);

    const n = this.displaced.length;
    const vx = new Float64Array(n);
    const vy = new Float64Array(n);
    const vz = new Float64Array(n);
    const sx = new Float64Array(n);
    const syArr = new Float64Array(n);

    for (let i = 0; i < n; i++) {
      const p = this.displaced[i];
      const pr = project(p[0], p[1], p[2]);
      vx[i] = pr.rx;
      vy[i] = pr.ry;
      vz[i] = pr.rz;
      sx[i] = pr.sx;
      syArr[i] = pr.sy;
    }

    const parsed = this.vertexColors.map(parseColor);
    const decl = (this.sunDeclinationDeg * Math.PI) / 180;
    const sunWorldX = Math.cos(decl) * Math.cos(this.sunLongitudeRad);
    const sunWorldY = Math.sin(decl);
    const sunWorldZ = Math.cos(decl) * Math.sin(this.sunLongitudeRad);
    const sunRx = cy * sunWorldX + sy * sunWorldZ;
    const sunRz0 = -sy * sunWorldX + cy * sunWorldZ;
    const sunRy = cp * sunWorldY - sp * sunRz0;
    const sunRz = sp * sunWorldY + cp * sunRz0;

    const camLight: Vec = [0.52, 0.58, 0.63];
    const camLen = Math.hypot(...camLight);
    const clx = camLight[0] / camLen,
      cly = camLight[1] / camLen,
      clz = camLight[2] / camLen;

    const tris: {
      a: number;
      b: number;
      c: number;
      depth: number;
      fill: string;
    }[] = [];

    const m = this.mesh;
    for (const [a, b, c] of m.triangles) {
      const ax = vx[b] - vx[a],
        ay = vy[b] - vy[a],
        az = vz[b] - vz[a];
      const bx = vx[c] - vx[a],
        by = vy[c] - vy[a],
        bz = vz[c] - vz[a];
      const nx = ay * bz - az * by;
      const ny = az * bx - ax * bz;
      const nz = ax * by - ay * bx;
      const nLen = Math.hypot(nx, ny, nz);
      if (nLen === 0 || nz / nLen < -0.05) continue;

      const ux = nx / nLen,
        uy = ny / nLen,
        uz = nz / nLen;
      const isOceanTri =
        this.showOcean &&
        m.isWater[a] === 1 &&
        m.isWater[b] === 1 &&
        m.isWater[c] === 1;

      const c0 = parsed[m.parentCell[a]] ?? [120, 140, 110];
      const c1 = parsed[m.parentCell[b]] ?? [120, 140, 110];
      const c2 = parsed[m.parentCell[c]] ?? [120, 140, 110];
      const r = (c0[0] + c1[0] + c2[0]) / 3;
      const g = (c0[1] + c1[1] + c2[1]) / 3;
      const bl = (c0[2] + c1[2] + c2[2]) / 3;

      let rr = 0,
        gg = 0,
        bb = 0;
      if (this.dayNight) {
        const cx = vx[a] + vx[b] + vx[c];
        const cyM = vy[a] + vy[b] + vy[c];
        const cz = vz[a] + vz[b] + vz[c];
        const cLen = Math.hypot(cx, cyM, cz) || 1;
        const cDotS = (cx * sunRx + cyM * sunRy + cz * sunRz) / cLen;
        const ndl = Math.max(0, ux * sunRx + uy * sunRy + uz * sunRz);
        const dayW = Math.max(0, Math.min(1, (cDotS + 0.14) / 0.22));
        const twilight = Math.max(0, 1 - Math.abs(cDotS + 0.03) / 0.11);
        const shade = 0.15 + (0.28 + 0.82 * ndl - 0.15) * dayW;
        const spec =
          isOceanTri && this.isOceanFieldStyle && dayW > 0.2
            ? Math.pow(ndl, 10) * 32 * dayW
            : 0;
        rr = Math.min(255, Math.round(r * shade + twilight * 26 + spec));
        gg = Math.min(255, Math.round(g * shade + twilight * 10 + spec));
        bb = Math.min(
          255,
          Math.round(bl * shade + (1 - dayW) * 8 - twilight * 5 + spec),
        );
      } else {
        const ndl = Math.max(0, ux * clx + uy * cly + uz * clz);
        const spec =
          isOceanTri && this.isOceanFieldStyle ? Math.pow(ndl, 10) * 34 : 0;
        const shade = 0.42 + 0.68 * ndl;
        rr = Math.min(255, Math.round(r * shade + spec));
        gg = Math.min(255, Math.round(g * shade + spec));
        bb = Math.min(255, Math.round(bl * shade + spec));
      }

      tris.push({
        a,
        b,
        c,
        depth: (vz[a] + vz[b] + vz[c]) / 3,
        fill: `rgb(${Math.max(0, rr)},${Math.max(0, gg)},${Math.max(0, bb)})`,
      });
    }

    tris.sort((p, q) => p.depth - q.depth);
    this.hitTris = new Array(tris.length);

    ctx.lineWidth = m.detailLevel > 0 ? 0.35 : 0.6;
    ctx.lineJoin = "round";
    ctx.strokeStyle = "rgba(7, 17, 26, 0.22)";
    for (let i = 0; i < tris.length; i++) {
      const t = tris[i];
      const x0 = sx[t.a],
        y0 = syArr[t.a];
      const x1 = sx[t.b],
        y1 = syArr[t.b];
      const x2 = sx[t.c],
        y2 = syArr[t.c];
      this.hitTris[i] = { x0, y0, x1, y1, x2, y2, a: t.a, b: t.b, c: t.c };
      ctx.beginPath();
      ctx.moveTo(x0, y0);
      ctx.lineTo(x1, y1);
      ctx.lineTo(x2, y2);
      ctx.closePath();
      ctx.fillStyle = t.fill;
      ctx.fill();
      ctx.stroke();
    }

    // Night-side city lights
    if (this.dayNight && this.cityCells.length > 0) {
      for (const cIdx of this.cityCells) {
        if (cIdx < 0 || cIdx >= n || vz[cIdx] <= 0.05) continue;
        const cDotS = vx[cIdx] * sunRx + vy[cIdx] * sunRy + vz[cIdx] * sunRz;
        if (cDotS >= 0.04) continue;
        const intensity = Math.min(1, (-cDotS + 0.06) * 2.5);
        ctx.fillStyle = `rgba(255, 206, 102, ${(0.35 * intensity).toFixed(2)})`;
        ctx.beginPath();
        ctx.arc(sx[cIdx], syArr[cIdx], 4.2, 0, Math.PI * 2);
        ctx.fill();
        ctx.fillStyle = `rgba(255, 232, 160, ${(0.9 * intensity).toFixed(2)})`;
        ctx.beginPath();
        ctx.arc(sx[cIdx], syArr[cIdx], 1.7, 0, Math.PI * 2);
        ctx.fill();
      }
    }

    drawGuides(true);

    if (this.selected >= 0 && this.selected < n && vz[this.selected] > -0.1) {
      ctx.beginPath();
      ctx.arc(sx[this.selected], syArr[this.selected], 5.5, 0, Math.PI * 2);
      ctx.fillStyle = "#ffc773";
      ctx.fill();
      ctx.lineWidth = 1.6;
      ctx.strokeStyle = "#08141e";
      ctx.stroke();
    }
  }
}
