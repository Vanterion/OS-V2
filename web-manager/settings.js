// Stage 01: secure Settings interface. Device API is added in the next integration stage.
const $ = (id) => document.getElementById(id);
const sliders = [["brightness","brightnessValue"],["volume","volumeValue"]];
for (const [input, output] of sliders) {
  $(input).addEventListener("input", () => { $(output).value = $(input).value + "%"; });
}
async function checkDevice() {
  try {
    const response = await fetch("/api/os/status", { headers: { "Accept": "application/json" }, cache: "no-store" });
    if (!response.ok) throw new Error("Device API unavailable");
    const data = await response.json();
    $("deviceState").textContent = data.online ? "Device online" : "Device offline";
    $("deviceDetail").textContent = data.online ? "Connected to VANTERION OS" : "Waiting for device connection";
    $("stateDot").style.background = data.online ? "#55d69b" : "#8b91a1";
    $("wifiState").textContent = data.wifi || "Unknown";
    $("ipAddress").textContent = data.ip || "—";
    $("apiState").textContent = "Connected";
    $("firmwareVersion").textContent = data.firmware || "Unknown";
    $("lastSeen").textContent = data.lastSeen || "Just now";
  } catch {
    $("deviceState").textContent = "Not connected";
    $("deviceDetail").textContent = "Device API integration pending";
    $("stateDot").style.background = "#d5a64d";
    $("apiState").textContent = "Not configured";
  }
}
checkDevice();
