#!/usr/bin/env python3
"""
Test script for Raman Spectroscopy CCD System
Reads data from USB CDC and displays spectrum
"""

import serial
import numpy as np
import matplotlib.pyplot as plt
from matplotlib.animation import FuncAnimation
import argparse
import sys
import struct
import time

class CCDReader:
    """Class to handle CCD data acquisition"""
    
    def __init__(self, port='/dev/ttyACM0', baudrate=115200):
        """Initialize serial connection"""
        self.port = port
        self.baudrate = baudrate
        self.buffer_size = 6000
        self.bytes_per_frame = self.buffer_size * 2  # 16-bit samples
        self.ser = None
        
    def connect(self):
        """Connect to USB CDC device"""
        try:
            self.ser = serial.Serial(
                port=self.port,
                baudrate=self.baudrate,
                bytesize=serial.EIGHTBITS,
                parity=serial.PARITY_NONE,
                stopbits=serial.STOPBITS_ONE,
                timeout=2.0
            )
            print(f"Connected to {self.port}")
            time.sleep(2)  # Wait for device to initialize
            return True
        except serial.SerialException as e:
            print(f"Error connecting to {self.port}: {e}")
            return False
            
    def read_frame(self):
        """Read one complete frame of CCD data"""
        if not self.ser or not self.ser.is_open:
            return None
            
        try:
            # Read raw bytes
            data = self.ser.read(self.bytes_per_frame)
            
            if len(data) != self.bytes_per_frame:
                print(f"Warning: Incomplete frame ({len(data)} bytes)")
                return None
                
            # Convert to numpy array (little-endian 16-bit unsigned)
            pixels = np.frombuffer(data, dtype=np.uint16)
            
            return pixels
            
        except Exception as e:
            print(f"Error reading frame: {e}")
            return None
            
    def close(self):
        """Close serial connection"""
        if self.ser and self.ser.is_open:
            self.ser.close()
            print("Connection closed")

class SpectrumPlotter:
    """Class to handle real-time spectrum plotting"""
    
    def __init__(self, reader, live=False):
        """Initialize plotter"""
        self.reader = reader
        self.live = live
        self.fig, self.ax = plt.subplots(figsize=(12, 6))
        self.line, = self.ax.plot([], [], 'b-', linewidth=0.5)
        self.ax.set_xlabel('Pixel Index')
        self.ax.set_ylabel('Intensity (ADU)')
        self.ax.set_title('Raman Spectrum - TCD1304G')
        self.ax.grid(True, alpha=0.3)
        self.ax.set_xlim(0, 6000)
        self.ax.set_ylim(0, 4096)
        
        self.frame_count = 0
        self.fps_text = self.ax.text(0.02, 0.95, '', 
                                     transform=self.ax.transAxes,
                                     verticalalignment='top')
        
    def plot_single(self):
        """Plot single frame"""
        pixels = self.reader.read_frame()
        
        if pixels is not None:
            self.line.set_data(range(len(pixels)), pixels)
            self.ax.set_ylim(0, max(4096, np.max(pixels) * 1.1))
            plt.draw()
            plt.pause(0.001)
            return True
        return False
        
    def update(self, frame):
        """Update function for animation"""
        start_time = time.time()
        
        pixels = self.reader.read_frame()
        
        if pixels is not None:
            self.line.set_data(range(len(pixels)), pixels)
            self.ax.set_ylim(0, max(4096, np.max(pixels) * 1.1))
            
            self.frame_count += 1
            fps = 1.0 / (time.time() - start_time)
            self.fps_text.set_text(f'Frame: {self.frame_count}, FPS: {fps:.1f}')
            
        return self.line, self.fps_text
        
    def show_live(self):
        """Show live plot"""
        ani = FuncAnimation(self.fig, self.update, 
                           interval=50, blit=True, cache_frame_data=False)
        plt.show()
        
    def save_frame(self, filename='spectrum.txt'):
        """Save single frame to file"""
        pixels = self.reader.read_frame()
        
        if pixels is not None:
            np.savetxt(filename, pixels, fmt='%d')
            print(f"Frame saved to {filename}")
            return True
        return False

def main():
    """Main function"""
    parser = argparse.ArgumentParser(
        description='Test CCD Raman Spectroscopy System'
    )
    parser.add_argument('-p', '--port', default='/dev/ttyACM0',
                       help='Serial port (default: /dev/ttyACM0)')
    parser.add_argument('-b', '--baudrate', type=int, default=115200,
                       help='Baud rate (default: 115200)')
    parser.add_argument('-l', '--live', action='store_true',
                       help='Enable live plotting')
    parser.add_argument('-s', '--save', metavar='FILE',
                       help='Save single frame to file')
    parser.add_argument('-n', '--frames', type=int, default=1,
                       help='Number of frames to capture')
    
    args = parser.parse_args()
    
    # Create reader
    reader = CCDReader(port=args.port, baudrate=args.baudrate)
    
    # Connect
    if not reader.connect():
        sys.exit(1)
        
    try:
        # Create plotter
        plotter = SpectrumPlotter(reader, live=args.live)
        
        if args.live:
            # Live mode
            print("Starting live plot (press Ctrl+C to stop)...")
            plotter.show_live()
        elif args.save:
            # Save mode
            print(f"Saving frame to {args.save}...")
            if plotter.save_frame(args.save):
                print("Success!")
            else:
                print("Failed to capture frame")
        else:
            # Single frame mode
            print(f"Capturing {args.frames} frame(s)...")
            for i in range(args.frames):
                print(f"Frame {i+1}/{args.frames}")
                if not plotter.plot_single():
                    print("Failed to capture frame")
                    break
                if i < args.frames - 1:
                    time.sleep(0.1)
            plt.show()
            
    except KeyboardInterrupt:
        print("\nInterrupted by user")
    finally:
        reader.close()

if __name__ == '__main__':
    main()
