import { chromium } from "playwright-core";
import { resolve } from "node:path";
import { pathToFileURL } from "node:url";
import { strict as assert } from "node:assert";
const dir = resolve("../../Workspace");
const browser = await chromium.launch({
  channel: process.env.ATLAS_BROWSER || "chrome",
  headless: true,
});
try {
  const page = await browser.newPage({
    viewport: { width: 1440, height: 900 },
  });
  page.setDefaultTimeout(18000);
  const errors = [];
  page.on("pageerror", (e) => {
    console.error(e.message);
    errors.push(e.message);
  });
  page.on("request", (r) => assert.equal(new URL(r.url()).protocol, "file:"));
  await page.goto(pathToFileURL(resolve("../../build/Atlas/index.html")).href);
  const start = performance.now();
  await page
    .locator("#file")
    .setInputFiles(resolve(process.argv[2] || "../../Workspace/crust-v2.json"));
  await page.locator("main").waitFor();
  await page.locator("#legend").waitFor();
  console.log("Loaded in ms", Math.round(performance.now() - start));
  const heap = await page.evaluate(() => performance.memory?.usedJSHeapSize);
  if (heap) console.log("Approximate JS heap MiB", Math.round(heap / 1048576));
  await page.screenshot({ path: resolve(dir, "Atlas-test.png") });
  if (await page.isEnabled("#reference")) {
    await page.check("#reference");
    await page.screenshot({ path: resolve(dir, "Atlas-dual.png") });
  }
  if (await page.isEnabled("#remap")) {
    await page.check("#remap");
    await page.waitForFunction(() =>
      document.querySelector("#subtitle").textContent.includes("fixed cells"),
    );
    await page.click('[data-field="elevation"]');
    await page.click('[data-field="precipitation"]');
    await page.click('[data-field="temp_anomaly"]');
    await page.click('[data-field="ocean_current"]');
    await page.click('[data-field="vertical_wind"]');
    if (!(await page.locator('[data-field="biome"]').isDisabled())) {
      await page.click('[data-field="biome"]');
      await page.click('[data-field="npp"]');
      await page.click('[data-field="biomass"]');
      await page.click('[data-field="soil"]');
      await page.click('[data-field="moisture"]');
      await page.click('[data-field="pressure"]');
      await page.click('[data-field="snow"]');
      await page.click('[data-field="groundwater"]');
      await page.click('[data-field="lakes"]');
      await page.check("#seasonToggle");
      await page.locator("#seasonMonth").fill("6");
      await page.locator("#seasonMonth").dispatchEvent("input");
      assert.match(await page.innerText("#seasonClock"), /Jul/);
      await page.click('[data-field="civ"]');
      await page.click('[data-field="exploration"]');
      await page.click('[data-field="wildness"]');
      await page.click('[data-field="artifacts"]');
      await page.check("#roads");
    } else {
      await page.click('[data-field="pressure"]');
    }
    await page.check("#vectors");
    await page.click('[data-field="thickness"]');
    assert.match(await page.innerText("#panel"), /Parcel #/);
    await page.screenshot({ path: resolve(dir, "Atlas-remap.png") });
    await page.click('[data-tab="local"]');
    await page.locator("svg.local-map polygon[data-subcell]").first().waitFor();
    await page.locator("svg.cross-section rect").first().waitFor();
    const polygons = page.locator("svg.local-map polygon[data-subcell]");
    const polyCount = await polygons.count();
    assert.ok(polyCount >= 4);
    await polygons.nth(Math.min(1, polyCount - 1)).click();
    assert.match(await page.innerText("#panel"), /Tile \(/);
    await page.check("#localEvolve");
    assert.match(await page.innerText("#panel"), /Transported mass/);
    await page.screenshot({ path: resolve(dir, "Atlas-local.png") });
    await page.click('[data-tab="terrain"]');
    await page.locator("#terrainCanvas").waitFor();
    await page.selectOption("#terrainColor", "biome");
    await page.selectOption("#terrainColor", "lithology");
    await page.locator("#exportObj").waitFor();
    await page.locator("#exportSubsurfaceObj").waitFor();
    await page.screenshot({ path: resolve(dir, "Atlas-terrain.png") });
    if (!(await page.locator('[data-tab="eras"]').isDisabled())) {
      await page.click('[data-tab="eras"]');
      await page.locator("svg.eq-chart").waitFor();
      await page.locator("svg.orbit-diagram").waitFor();
      assert.match(
        await page.innerText("#panel"),
        /10-Year Equilibrium Series/,
      );
      assert.match(await page.innerText("#panel"), /Det \/ Surv \/ Rum/);
      if ((await page.locator("#civHistorySlider").count()) > 0) {
        await page.locator("#civHistorySlider").fill("0");
        await page.locator("#civHistorySlider").dispatchEvent("input");
      }
      await page.selectOption("#eraEventFilter", "discovery");
      await page.selectOption("#eraEventFilter", "all");
      await page.screenshot({ path: resolve(dir, "Atlas-eras.png") });
      await page.uncheck("#seasonToggle");
    }
    await page.click('[data-tab="local"]');
    await page.locator("[data-origin]").first().click();
    assert.match(await page.innerText("#panel"), /Initial layer/);
    await page.uncheck("#remap");
  }
  if (await page.isEnabled("#lowpoly3d")) {
    await page.click("#lowpoly3d");
    await page.locator("#planet3d").waitFor();
    await page.locator("#exportPlanetObj").waitFor();
    await page.uncheck("#planetDetail");
    await page.check("#planetDetail");
    await page.uncheck("#planetDayNight");
    await page.check("#planetDayNight");
    await page.uncheck("#planetAxis");
    await page.check("#planetAxis");
    await page.uncheck("#planetOcean");
    await page.check("#planetOcean");
    await page.screenshot({ path: resolve(dir, "Atlas-planet3d.png") });
    await page.click("#globe");
    if (await page.isChecked("#remap")) await page.uncheck("#remap");
  }
  const canvas = page.locator("#d3canvas");
  const box = await canvas.boundingBox();
  const from = await page.inputValue("#parcel");
  await canvas.click({
    position: { x: box.width / 2 + 60, y: box.height / 2 },
  });
  assert.notEqual(await page.inputValue("#parcel"), from);
  const end = await page.locator("#clock").innerText();
  await page.click("#flat");
  await page.selectOption("#element", "Cu");
  await page.selectOption("#stack", "mantle");
  await page.click("[data-field=chemistry]");
  await page.click("#prev");
  assert.notEqual(await page.locator("#clock").innerText(), end);
  assert(await page.locator("[data-field=magnetic]").isDisabled());
  await page.click("#next");
  await page.locator("[data-field=magnetic]").click();
  await page.click("#globe");
  await page.fill("#parcel", "0");
  await page.click("#search button");
  await page.click("[data-tab=strata]");
  await page.locator("[data-origin]").first().click();
  assert.match(await page.locator("#panel").innerText(), /Initial layer/);
  await page.click("#details");
  await page.locator("dialog[open]").waitFor();
  await page.click("#close");
  await page.locator("#file").setInputFiles({
    name: "bad.json",
    mimeType: "application/json",
    buffer: Buffer.from("{}"),
  });
  await page.locator("#status").waitFor();
  assert(await page.locator("main").isVisible());
  await page.click("#status");
  await page.setViewportSize({ width: 390, height: 820 });
  assert(await page.evaluate(() => document.body.scrollWidth <= innerWidth));
  if (process.argv[3]) {
    await page.setViewportSize({ width: 1440, height: 900 });
    await page.goto(pathToFileURL(resolve(process.argv[3])).href);
    await page.locator("main").waitFor();
    await page.click("#play");
    await page.waitForFunction(
      () => document.getElementById("step").value === "1",
    );
    await page.click("#play");
  }
  assert.deepEqual(errors, []);
  console.log("Atlas browser checks passed");
} finally {
  await browser.close();
}
