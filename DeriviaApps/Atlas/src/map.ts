import {
  geoPath,
  geoGraticule,
  geoOrthographic,
  geoEquirectangular,
  geoDistance,
  type GeoProjection,
} from "d3-geo";
import { geoVoronoi } from "d3-geo-voronoi";
import { coordinates, type Parcel } from "./model.ts";
export class AtlasMap {
  canvas: HTMLCanvasElement;
  projection!: GeoProjection;
  mesh?: ReturnType<typeof geoVoronoi>;
  cells: GeoJSON.Feature<GeoJSON.Polygon>[] = [];
  sites: [number, number][] = [];
  colors: string[] = [];
  selected = 0;
  lon = 0;
  lat = 10;
  zoom = 1;
  flat = false;
  grid = true;
  edges = false;
  showVectors = false;
  vectors?: {
    site: [number, number];
    tip: [number, number];
    isOcean: boolean;
  }[];
  showRoads = false;
  roads?: { a: [number, number]; b: [number, number] }[];
  cities?: { site: [number, number]; tier: number }[];
  reference?: GeoJSON.MultiLineString;
  showReference = false;
  private radius = 0;
  private raf = 0;
  private graticule = geoGraticule().step([20, 20])();
  constructor(
    canvas: HTMLCanvasElement,
    pick: (id: number) => void,
    hover: (id: number) => void,
  ) {
    this.canvas = canvas;
    new ResizeObserver(() => this.request()).observe(canvas);
    let drag: { x: number; y: number; lon: number; lat: number } | undefined;
    canvas.onpointerdown = (e) => {
      canvas.setPointerCapture(e.pointerId);
      drag = { x: e.clientX, y: e.clientY, lon: this.lon, lat: this.lat };
    };
    canvas.onpointermove = (e) => {
      if (drag) {
        const scale = 55 / this.radius;
        this.lon = drag.lon - (e.clientX - drag.x) * scale;
        if (!this.flat)
          this.lat = Math.max(
            -89,
            Math.min(89, drag.lat + (e.clientY - drag.y) * scale),
          );
        this.request();
      } else hover(this.hit(e.offsetX, e.offsetY));
    };
    canvas.onpointerup = (e) => {
      if (drag && Math.hypot(e.clientX - drag.x, e.clientY - drag.y) < 4) {
        const id = this.hit(e.offsetX, e.offsetY);
        if (id >= 0) pick(id);
      }
      drag = undefined;
    };
    canvas.onpointercancel = () => {
      drag = undefined;
    };
    canvas.onpointerleave = () => hover(-1);
    canvas.onwheel = (e) => {
      if (!this.flat) {
        e.preventDefault();
        this.magnify(Math.exp(-e.deltaY * 0.001));
      }
    };
  }
  magnify(f: number) {
    this.zoom = Math.min(5, Math.max(0.65, this.zoom * f));
    this.request();
  }
  focus(id: number) {
    const point = this.sites[id];
    if (!point) return;
    this.lon = point[0];
    this.lat = point[1];
    this.request();
  }
  setFrame(parcels: Parcel[]) {
    const sites = parcels.map((p) => coordinates(p.normal));
    const mesh = geoVoronoi(sites);
    const cells = mesh.polygons().features;
    if (cells.length !== sites.length)
      throw Error("Cannot tessellate these parcel positions.");
    this.sites = sites;
    this.mesh = mesh;
    this.cells = cells;
  }
  hit(x: number, y: number) {
    const dx = x - this.canvas.clientWidth / 2,
      dy = y - this.canvas.clientHeight / 2;
    if (
      !this.projection ||
      !this.mesh ||
      (this.flat
        ? Math.abs(dx) > Math.PI * this.radius ||
          Math.abs(dy) > (Math.PI * this.radius) / 2
        : Math.hypot(dx, dy) > this.radius)
    )
      return -1;
    const point = this.projection.invert?.([x, y]);
    return point ? this.mesh.find(...point) : -1;
  }
  request() {
    if (!this.raf)
      this.raf = requestAnimationFrame(() => {
        this.raf = 0;
        this.draw();
      });
  }
  draw() {
    if (!this.cells.length) return;
    const c = this.canvas,
      w = c.clientWidth,
      h = c.clientHeight,
      ratio = Math.min(devicePixelRatio, 2);
    if (!w || !h) return;
    c.width = w * ratio;
    c.height = h * ratio;
    const ctx = c.getContext("2d")!;
    ctx.scale(ratio, ratio);
    const cx = w / 2,
      cy = h / 2;
    const r = (this.radius = this.flat
      ? Math.min(w - 24, (h - 24) * 2) / (2 * Math.PI)
      : 0.46 * Math.min(w, h) * this.zoom);
    const project = (this.projection = (
      this.flat ? geoEquirectangular() : geoOrthographic()
    )
      .translate([cx, cy])
      .scale(r)
      .precision(0.55)
      .rotate([-this.lon, this.flat ? 0 : -this.lat]));
    const path = geoPath(project, ctx);
    ctx.lineJoin = "round";
    if (!this.flat) {
      ctx.beginPath();
      ctx.arc(cx, cy, r, 0, Math.PI * 2);
      ctx.fillStyle = "#184558";
      ctx.shadowColor = "#56b4c853";
      ctx.shadowBlur = 28;
      ctx.fill();
      ctx.shadowBlur = 0;
    }
    this.cells.forEach((feature, id) => {
      if (!feature.geometry) return;
      ctx.beginPath();
      path(feature);
      ctx.fillStyle = this.colors[id];
      ctx.fill();
      ctx.lineWidth = this.edges ? 0.65 : 1;
      ctx.strokeStyle = this.edges ? "#06162288" : this.colors[id];
      ctx.stroke();
    });
    if (!this.flat) {
      ctx.beginPath();
      ctx.arc(cx, cy, r, 0, Math.PI * 2);
      const gradient = ctx.createRadialGradient(
        cx - r * 0.22,
        cy - r * 0.3,
        r * 0.18,
        cx,
        cy,
        r,
      );
      gradient.addColorStop(0, "#ffffff0e");
      gradient.addColorStop(0.72, "#05102710");
      gradient.addColorStop(1, "#02091d74");
      ctx.fillStyle = gradient;
      ctx.fill();
      ctx.strokeStyle = "#acf1fc95";
      ctx.lineWidth = 1.4;
      ctx.stroke();
    }
    if (this.showReference && this.reference) {
      ctx.beginPath();
      path(this.reference);
      ctx.strokeStyle = "#ffe8a2cc";
      ctx.lineWidth = 0.85;
      ctx.stroke();
    }
    if (this.grid) {
      ctx.beginPath();
      path(this.graticule);
      ctx.strokeStyle = "#d0edf744";
      ctx.lineWidth = 0.7;
      ctx.stroke();
    }
    if (this.showVectors && this.vectors?.length) {
      ctx.lineWidth = 1.15;
      for (const vec of this.vectors) {
        if (
          !this.flat &&
          geoDistance(vec.site, [this.lon, this.lat]) >= Math.PI / 2 - 0.05
        )
          continue;
        const p0 = project(vec.site),
          p1 = project(vec.tip);
        if (!p0 || !p1) continue;
        const dx = p1[0] - p0[0],
          dy = p1[1] - p0[1];
        const len = Math.hypot(dx, dy);
        if (!(len > 2) || (this.flat && len > w * 0.25)) continue;
        const ang = Math.atan2(dy, dx);
        const head = Math.min(4.5, 0.36 * len);
        ctx.strokeStyle = vec.isOcean ? "#5ee7ffdd" : "#ffd57acc";
        ctx.beginPath();
        ctx.moveTo(p0[0], p0[1]);
        ctx.lineTo(p1[0], p1[1]);
        ctx.moveTo(p1[0], p1[1]);
        ctx.lineTo(
          p1[0] - head * Math.cos(ang - 0.48),
          p1[1] - head * Math.sin(ang - 0.48),
        );
        ctx.moveTo(p1[0], p1[1]);
        ctx.lineTo(
          p1[0] - head * Math.cos(ang + 0.48),
          p1[1] - head * Math.sin(ang + 0.48),
        );
        ctx.stroke();
      }
    }
    if (this.showRoads && this.roads?.length) {
      ctx.strokeStyle = "#f49d52cc";
      ctx.lineWidth = 1.4;
      for (const rd of this.roads) {
        if (
          !this.flat &&
          (geoDistance(rd.a, [this.lon, this.lat]) >= Math.PI / 2 - 0.05 ||
            geoDistance(rd.b, [this.lon, this.lat]) >= Math.PI / 2 - 0.05)
        )
          continue;
        const p0 = project(rd.a),
          p1 = project(rd.b);
        if (!p0 || !p1) continue;
        if (this.flat && Math.hypot(p1[0] - p0[0], p1[1] - p0[1]) > w * 0.25)
          continue;
        ctx.beginPath();
        ctx.moveTo(p0[0], p0[1]);
        ctx.lineTo(p1[0], p1[1]);
        ctx.stroke();
      }
      if (this.cities?.length) {
        for (const c of this.cities) {
          if (
            !this.flat &&
            geoDistance(c.site, [this.lon, this.lat]) >= Math.PI / 2 - 0.04
          )
            continue;
          const pt = project(c.site);
          if (!pt) continue;
          ctx.beginPath();
          ctx.arc(pt[0], pt[1], 1.8 + 0.5 * c.tier, 0, 2 * Math.PI);
          ctx.fillStyle = c.tier >= 3 ? "#ffe8a2" : "#f49d52";
          ctx.fill();
          ctx.lineWidth = 0.8;
          ctx.strokeStyle = "#081420";
          ctx.stroke();
        }
      }
    }
    const point = this.sites[this.selected];
    if (this.flat || geoDistance(point, [this.lon, this.lat]) < Math.PI / 2) {
      const [x, y] = project(point)!;
      ctx.beginPath();
      path(this.cells[this.selected]);
      ctx.strokeStyle = "white";
      ctx.lineWidth = 1.4;
      ctx.stroke();
      ctx.beginPath();
      ctx.arc(x, y, 5, 0, 2 * Math.PI);
      ctx.fillStyle = "#081420";
      ctx.fill();
      ctx.lineWidth = 2;
      ctx.stroke();
    }
  }
}
