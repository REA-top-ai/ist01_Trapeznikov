FROM ubuntu:24.04 AS compiler
RUN apt-get update && apt-get install -y --no-install-recommends git ca-certificates cmake g++ libssl-dev libcurl4-openssl-dev make
WORKDIR /v3
COPY vendor/sdk vendor/sdk
COPY CMakeLists.txt bot.cpp ./
COPY include include
COPY tests tests
RUN cmake -S . -B build -DKF_ONLINE=ON -DCMAKE_BUILD_TYPE=Release && cmake --build build --parallel 3 && ctest --test-dir build --output-on-failure
FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates libcurl4t64 libstdc++6 && rm -rf /var/lib/apt/lists/*
COPY --from=compiler /v3/build/v3 /usr/local/bin/v3
ENTRYPOINT ["v3"]
