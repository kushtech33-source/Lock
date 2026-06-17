package com.smartlockpro.app

import android.content.SharedPreferences
import android.os.Bundle
import android.widget.Button
import android.widget.EditText
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import okhttp3.Call
import okhttp3.Callback
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import okhttp3.Response
import java.io.IOException
import java.util.concurrent.TimeUnit

class MainActivity : AppCompatActivity() {

    private lateinit var ipInput: EditText
    private lateinit var numbersInput: EditText
    private lateinit var statusText: TextView
    private lateinit var prefs: SharedPreferences

    private val client = OkHttpClient.Builder()
        .connectTimeout(5, TimeUnit.SECONDS)
        .readTimeout(5, TimeUnit.SECONDS)
        .build()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)

        prefs = getSharedPreferences("smartlock_prefs", MODE_PRIVATE)

        ipInput = findViewById(R.id.ipInput)
        numbersInput = findViewById(R.id.numbersInput)
        statusText = findViewById(R.id.statusText)

        ipInput.setText(prefs.getString("esp32_ip", "192.168.1.50"))

        findViewById<Button>(R.id.btnSaveIp).setOnClickListener {
            val ip = ipInput.text.toString().trim()
            prefs.edit().putString("esp32_ip", ip).apply()
            Toast.makeText(this, "ESP32 IP saved: $ip", Toast.LENGTH_SHORT).show()
        }

        findViewById<Button>(R.id.btnLock).setOnClickListener { sendCommand("/lock") }
        findViewById<Button>(R.id.btnUnlock).setOnClickListener { sendCommand("/unlock") }
        findViewById<Button>(R.id.btnArm).setOnClickListener { sendCommand("/arm") }
        findViewById<Button>(R.id.btnDisarm).setOnClickListener { sendCommand("/disarm") }
        findViewById<Button>(R.id.btnTestCall).setOnClickListener { sendCommand("/testcall") }
        findViewById<Button>(R.id.btnRefresh).setOnClickListener { fetchStatus() }
        findViewById<Button>(R.id.btnSaveNumbers).setOnClickListener {
            saveNumbers(numbersInput.text.toString().trim())
        }

        fetchStatus()
    }

    private fun getBaseUrl(): String {
        val ip = prefs.getString("esp32_ip", "192.168.1.50")
        return "http://$ip"
    }

    private fun sendCommand(path: String) {
        val request = Request.Builder().url(getBaseUrl() + path).build()
        client.newCall(request).enqueue(object : Callback {
            override fun onFailure(call: Call, e: IOException) {
                runOnUiThread {
                    Toast.makeText(this@MainActivity, "Connection failed: ${e.message}", Toast.LENGTH_SHORT).show()
                }
            }

            override fun onResponse(call: Call, response: Response) {
                val body = response.body?.string() ?: ""
                runOnUiThread {
                    Toast.makeText(this@MainActivity, body, Toast.LENGTH_SHORT).show()
                    fetchStatus()
                }
            }
        })
    }

    private fun saveNumbers(numbers: String) {
        val body = numbers.toRequestBody("text/plain".toMediaType())
        val request = Request.Builder().url(getBaseUrl() + "/setnumbers").post(body).build()
        client.newCall(request).enqueue(object : Callback {
            override fun onFailure(call: Call, e: IOException) {
                runOnUiThread {
                    Toast.makeText(this@MainActivity, "Failed: ${e.message}", Toast.LENGTH_SHORT).show()
                }
            }

            override fun onResponse(call: Call, response: Response) {
                val body = response.body?.string() ?: ""
                runOnUiThread {
                    Toast.makeText(this@MainActivity, body, Toast.LENGTH_SHORT).show()
                }
            }
        })
    }

    private fun fetchStatus() {
        val request = Request.Builder().url(getBaseUrl() + "/status").build()
        client.newCall(request).enqueue(object : Callback {
            override fun onFailure(call: Call, e: IOException) {
                runOnUiThread {
                    statusText.text = "Status: Offline / Unreachable"
                }
            }

            override fun onResponse(call: Call, response: Response) {
                val body = response.body?.string() ?: ""
                runOnUiThread {
                    statusText.text = "Status: $body"
                }
            }
        })
    }
}
