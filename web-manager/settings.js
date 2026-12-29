// Stage 01: secure Settings interface. Device API is added in the next integration stage.
const $ = (id) => document.getElementById(id);
const sliders = [["brightness","brightnessValue"],["volume","volumeValue"]];
for (const [input, output] of sliders) {
  $(input).addEventListener("input", () => { $(output).value = $(input).value + "%"; });
}
async function checkDevice() {
  const controller = new AbortController();
  const timeoutId = window.setTimeout(() => controller.abort(), 5000);
  try {
    const response = await fetch("/api/os/status", { headers: { "Accept": "application/json" }, cache: "no-store", signal: controller.signal });
    if (!response.ok) throw new Error("Device API unavailable");
    const data = await response.json();
    $("deviceState").textContent = data.online ? "Device online" : "Device offline";
    $("deviceDetail").textContent = data.online ? "Connected to VANTERION OS" : "Waiting for device connection";
    $("stateDot").className = "state-dot " + (data.online ? "is-online" : "is-offline");
    $("wifiState").textContent = data.wifi || "Unknown";
    $("ipAddress").textContent = data.ip || "—";
    $("apiState").textContent = "Connected";
    $("firmwareVersion").textContent = data.firmware || "Unknown";
    $("lastSeen").textContent = data.lastSeen || "Just now";
  } catch {
    $("deviceState").textContent = "Not connected";
    $("deviceDetail").textContent = "Device API integration pending";
    $("stateDot").className = "state-dot is-warning";
    $("apiState").textContent = "Not configured";
    $("notice").textContent = "Read-only preview. Device status is unavailable; controls remain disabled until the authenticated command API and firmware acknowledgements are tested.";
  } finally {
    window.clearTimeout(timeoutId);
  }
}
checkDevice();
