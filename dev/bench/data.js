window.BENCHMARK_DATA = {
  "lastUpdate": 1796142633539,
  "repoUrl": "https://github.com/Zanders214/Saturator",
  "entries": {
    "ZandersSaturator DSP": [
      {
        "commit": {
          "author": {
            "name": "Dennis Zanders",
            "username": "Zanders214",
            "email": "152227414+Zanders214@users.noreply.github.com"
          },
          "committer": {
            "name": "Dennis Zanders",
            "username": "Zanders214",
            "email": "152227414+Zanders214@users.noreply.github.com"
          },
          "id": "decdd17685fa0ef5f0519ebb5e31f72218675b15",
          "message": "-",
          "timestamp": "2026-12-01T14:07:54Z",
          "url": "https://github.com/Zanders214/Saturator/commit/decdd17685fa0ef5f0519ebb5e31f72218675b15"
        },
        "date": 1796134394007,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "processBlock",
            "value": 88481.884,
            "unit": "ns/block"
          },
          {
            "name": "DSP load @48k/512",
            "value": 0.83,
            "unit": "%"
          }
        ]
      },
      {
        "commit": {
          "author": {
            "email": "152227414+Zanders214@users.noreply.github.com",
            "name": "Dennis Zanders",
            "username": "Zanders214"
          },
          "committer": {
            "email": "noreply@github.com",
            "name": "GitHub",
            "username": "web-flow"
          },
          "distinct": true,
          "id": "7455964ad948e439656aaeb847f37f39b186fb08",
          "message": "Merge pull request #1 from Zanders214/fix/sonar-build-parallelism\n\nCap SonarCloud build at 4 parallel jobs",
          "timestamp": "2026-12-01T17:27:10+01:00",
          "tree_id": "0e75f237ed87c659e1c8126bd258fd6e73d5485d",
          "url": "https://github.com/Zanders214/Saturator/commit/7455964ad948e439656aaeb847f37f39b186fb08"
        },
        "date": 1796142632990,
        "tool": "customSmallerIsBetter",
        "benches": [
          {
            "name": "processBlock",
            "value": 63115.962,
            "unit": "ns/block"
          },
          {
            "name": "DSP load @48k/512",
            "value": 0.592,
            "unit": "%"
          }
        ]
      }
    ]
  }
}