CREATE TABLE IF NOT EXISTS systems (
  host TEXT PRIMARY KEY CHECK(host IN ('pc','pi')),
  sent INTEGER NOT NULL,
  received INTEGER NOT NULL,
  metrics TEXT NOT NULL
);
