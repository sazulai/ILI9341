static const char index_html[] = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
    <meta name="viewport" content="width=device-width, initial-scale=1">
    <title>Internet Radio - Station Upload</title>
    <style>
        body {
            font-family: Arial, sans-serif;
            max-width: 600px;
            margin: 50px auto;
            padding: 20px;
            background: #1a1a2e;
            color: #eee;
        }
        h1 { color: #00d4ff; text-align: center; }
        .container {
            background: #16213e;
            padding: 30px;
            border-radius: 10px;
            box-shadow: 0 4px 6px rgba(0,0,0,0.3);
        }
        .upload-form {
            display: flex;
            flex-direction: column;
            gap: 15px;
        }
        input[type="file"] {
            padding: 10px;
            background: #0f3460;
            border: 1px solid #00d4ff;
            border-radius: 5px;
            color: #eee;
        }
        button {
            padding: 12px 24px;
            background: #00d4ff;
            color: #1a1a2e;
            border: none;
            border-radius: 5px;
            cursor: pointer;
            font-size: 16px;
            font-weight: bold;
        }
        button:hover { background: #00a8cc; }
        .status {
            margin-top: 20px;
            padding: 15px;
            border-radius: 5px;
            display: none;
        }
        .success { background: #1b4332; color: #95d5b2; display: block; }
        .error { background: #5c1a1a; color: #f8d7da; display: block; }
        .info { margin-top: 20px; font-size: 14px; color: #888; }
    </style>
</head>
<body>
    <div class="container">
        <h1>Internet Radio</h1>
        <form class="upload-form" id="uploadForm" enctype="multipart/form-data">
            <label>Upload Station List (JSON):</label>
            <input type="file" name="file" id="fileInput" accept=".json">
            <button type="submit">Upload Stations</button>
        </form>
        <div class="status" id="status"></div>
        <div class="info">
            <p>JSON format:</p>
            <pre style="font-size:12px;">
{
  "streams": [
    {
      "title": "Station Name",
      "genre": "Genre",
      "url": "http://stream.url"
    }
  ]
}</pre>
        </div>
    </div>
    <script>
        document.getElementById('uploadForm').addEventListener('submit', async (e) => {
            e.preventDefault();
            const fileInput = document.getElementById('fileInput');
            const status = document.getElementById('status');

            if (!fileInput.files[0]) {
                status.textContent = 'Please select a file';
                status.className = 'status error';
                return;
            }

            const formData = new FormData();
            formData.append('file', fileInput.files[0]);

            try {
                const response = await fetch('/upload', {
                    method: 'POST',
                    body: formData
                });

                if (response.ok) {
                    status.textContent = 'Stations uploaded successfully! Radio will restart.';
                    status.className = 'status success';
                } else {
                    status.textContent = 'Upload failed: ' + await response.text();
                    status.className = 'status error';
                }
            } catch (err) {
                status.textContent = 'Error: ' + err.message;
                status.className = 'status error';
            }
        });
    </script>
</body>
</html>
)rawliteral";
