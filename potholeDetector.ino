// Libraries
#include <Wire.h>
#include <MPU6050_light.h>      
#include <ESP8266WiFi.h>         
#include <ESP8266WebServer.h>     

// USER CONFIGURATION
const char* WIFI_SSID = "kr_lt";      
const char* WIFI_PASS = "12345678";   
// 

//  VARIABLES & OBJECTS 
MPU6050 mpu(Wire);
ESP8266WebServer server(80); // Create a web server on port 80

const int ledPin = D5;
float POTHOLE_THRESHOLD = 2.5;

// Global variable to hold the latest sensor reading
float last_magnitude = 0;

// State logic for pothole detection 
bool inPotholeEvent = false;


// +++ The HTML/JavaScript "Gateway" Page ++++++++++
const char* GATEWAY_PAGE = R"HTML(
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>Pothole Gateway</title>
    <style>
        body { font-family: -apple-system, BlinkMacSystemFont, sans-serif; background: #111; color: white; display: grid; place-items: center; min-height: 90vh; text-align: center; }
        #status { font-size: 2rem; font-weight: bold; }
        #log { font-family: monospace; text-align: left; background: #333; padding: 1rem; border-radius: 8px; max-height: 300px; overflow-y: scroll; width: 80%; }
        h1 { color: #00bcd4; }
    </style>
</head>
<body>
    <div>
        <h1>Pothole Gateway</h1>
        <h2 id="status">Connecting...</h2>
        <pre id="log">Waiting to start...</pre>
    </div>

<script>
    //  CONFIGURATION 
    const DEVICE_URL = "/data"; 
    const TS_WRITE_API_KEY = "HKNV4V9CX2HKHS9U"; // Your Write API Key
    const POTHOLE_THRESHOLD = 2.5;
    
    const POLLING_INTERVAL = 500; 
    const statusEl = document.getElementById("status");
    const logEl = document.getElementById("log");
    let inPotholeEvent = false;

    function log(message) {
        console.log(message);
        logEl.innerHTML = `[${new Date().toLocaleTimeString()}] ${message}\n` + logEl.innerHTML;
    }

    async function pollDevice() {
        try {
            const response = await fetch(DEVICE_URL);
            const data = await response.json();
            statusEl.textContent = `Magnitude: ${data.magnitude.toFixed(2)}`;
            checkPothole(data.magnitude);
        } catch (error) {
            statusEl.textContent = "Device Offline";
            log("Error fetching from device. Is it on and connected?");
        }
    }

    function checkPothole(magnitude) {
        if (magnitude > POTHOLE_THRESHOLD && inPotholeEvent == false) {
            inPotholeEvent = true; 
            log(`POTHOLE DETECTED! Magnitude: ${magnitude.toFixed(2)}`);
            getGpsAndUpload(magnitude);
        }
        if (magnitude < (POTHOLE_THRESHOLD - 0.5) && inPotholeEvent == true) {
            inPotholeEvent = false; 
            log("...event finished. Ready for next pothole.");
        }
    }

    function getGpsAndUpload(magnitude) {
        log("Getting GPS location...");
        navigator.geolocation.getCurrentPosition(
            (position) => {
                const lat = position.coords.latitude;
                const lon = position.coords.longitude;
                log(`GPS Found: ${lat.toFixed(5)}, ${lon.toFixed(5)}`);
                sendToThingSpeak(magnitude, lat, lon);
            },
            (error) => {
                log("Error getting GPS: " + error.message);
            }
        );
    }

    async function sendToThingSpeak(mag, lat, lon) {
        log("Sending to ThingSpeak...");
        const url = `https://api.thingspeak.com/update?api_key=${TS_WRITE_API_KEY}&field1=${mag}&field2=${lat}&field3=${lon}`;
        try {
            const response = await fetch(url, { method: 'POST' });
            if (response.status === 200) {
                log("✅ Data sent to ThingSpeak!");
            } else {
                log("❌ Error sending to ThingSpeak.");
            }
        } catch (error) {
            log("❌ Network error sending to ThingSpeak.");
        }
    }

    log("Gateway starting...");
    setInterval(pollDevice, POLLING_INTERVAL);
</script>
</body>
</html>
)HTML"; 



// +++ HELPER FUNCTION for LED Blinking ++++++++++++
void blinkLed(int times) {
  for (int i = 0; i < times; i++) {
    digitalWrite(ledPin, LOW);  // LED ON (active-low)
    delay(200);
    digitalWrite(ledPin, HIGH); // LED OFF
    delay(200);
  }
}

// +++ SETUP +++++++++++++++++++++++++++++++++++++++
void setup() {
  Serial.begin(115200);
  delay(1000);
  
  pinMode(ledPin, OUTPUT);
  digitalWrite(ledPin, HIGH); // HIGH is OFF for active-low
  
  Wire.begin(D2, D1); 
  
  byte status = mpu.begin();
  if (status != 0) {
    Serial.println("MPU6050 init failed!");
    while (1) delay(10);
  }
  Serial.println("MPU6050 connected.");
  mpu.calcOffsets();
  Serial.println("Calibration done.\n");

  // =WiFi Logic with Status Blinks 
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Connecting to WiFi");

  unsigned long wifiStartTime = millis();
  bool wifiConnected = false;

  // Try to connect for 20 seconds
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");

    // Timeout after 20 seconds
    if (millis() - wifiStartTime > 20000) { 
      Serial.println("\nWiFi Connection FAILED!");
      wifiConnected = false;
      break;
    }
  }

  // Check if we broke out of the loop because we connected
  if (WiFi.status() == WL_CONNECTED) {
      wifiConnected = true;
  }

  // --- Handle Success or Failure ---
  if (wifiConnected) {
    Serial.println("\nWiFi Connected!");
    blinkLed(2); // <-- Blink 2 times for success

    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP()); 

    // === Define server routes ===
    server.on("/", [](){
      Serial.println("Client requested gateway page.");
      server.send(200, "text/html", GATEWAY_PAGE);
    });
    
    server.on("/data", [](){
      Serial.println("Client requested /data");
      String json = "{";
      json += "\"magnitude\":" + String(last_magnitude);
      json += "}";
      server.send(200, "application/json", json); 
    });
    
    // 3. When you visit /reset, restart the chip
  server.on("/reset", [](){
    Serial.println("--- RESTARTING via web ---"); // <-- NEW LOG
    server.send(200, "text/plain", "Restarting device...");
    delay(200); // Give it time to send the message
    ESP.restart(); // The built-in reset function
  });

    server.begin(); // Start the server
    Serial.println("HTTP server started. Ready for requests.");

  } else {
    // WiFi failed to connect
    Serial.println("WiFi Error. Blinking 3 times and stopping.");
    blinkLed(3); // <-- Blink 3 times for error
    while(1) { delay(100); } // Stop the program
  }
}

// +++ LOOP ++++++++++++++++++++++++++++++++++++++++
void loop() {
  server.handleClient(); // Always listen for server requests
  
  // Always update the sensor data
  mpu.update(); 
  float ax = mpu.getAccX();
  float ay = mpu.getAccY();
  float az = mpu.getAccZ();
  last_magnitude = sqrt(ax * ax + ay * ay + az * az);
  
  // Print the magnitude to the serial monitor continuously
  Serial.print("Magnitude: ");
  Serial.println(last_magnitude);

  // === Pothole logic just for the LED ===
  if (last_magnitude > POTHOLE_THRESHOLD && !inPotholeEvent) {
    Serial.println("--- POTHOLE DETECTED by device ---");
    inPotholeEvent = true;
    digitalWrite(ledPin, LOW);  // Turn LED ON
    delay(100);
    digitalWrite(ledPin, HIGH); // Turn LED OFF
  }

  if (last_magnitude < (POTHOLE_THRESHOLD - 0.5) && inPotholeEvent) {
    Serial.println("...Event finished. Ready for next.");
    inPotholeEvent = false; // Ready for the next one
  }
  
  delay(50); // Shorter delay for a responsive server
}