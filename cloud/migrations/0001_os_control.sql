-- VANTERION OS remote control mailbox
-- Apply to the dedicated vanterion-os-control-db D1 database.

CREATE TABLE IF NOT EXISTS device_status (
  device_id TEXT PRIMARY KEY,
  device_name TEXT NOT NULL DEFAULT 'VANTERION',
  online INTEGER NOT NULL DEFAULT 0 CHECK (online IN (0, 1)),
  wifi TEXT,
  ip_address TEXT,
  firmware_version TEXT,
  brightness INTEGER NOT NULL DEFAULT 70 CHECK (brightness BETWEEN 0 AND 100),
  volume INTEGER NOT NULL DEFAULT 65 CHECK (volume BETWEEN 0 AND 100),
  muted INTEGER NOT NULL DEFAULT 0 CHECK (muted IN (0, 1)),
  last_seen INTEGER,
  updated_at INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS device_commands (
  id TEXT PRIMARY KEY,
  device_id TEXT NOT NULL,
  command TEXT NOT NULL CHECK (
    command IN ('set_name', 'set_brightness', 'set_volume', 'set_mute', 'set_wallpaper')
  ),
  payload TEXT NOT NULL,
  status TEXT NOT NULL DEFAULT 'pending' CHECK (
    status IN ('pending', 'claimed', 'acknowledged', 'expired', 'failed')
  ),
  created_at INTEGER NOT NULL,
  expires_at INTEGER NOT NULL,
  claimed_at INTEGER,
  acknowledged_at INTEGER,
  result TEXT
);

CREATE INDEX IF NOT EXISTS idx_device_commands_pending
  ON device_commands(device_id, status, created_at);

CREATE INDEX IF NOT EXISTS idx_device_commands_expiry
  ON device_commands(status, expires_at);
