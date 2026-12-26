// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk

import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import androidx.fragment.app.Fragment

class AboutFragment : Fragment() {
    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?,
                              savedInstanceState: Bundle?): View {
        return inflater.inflate(R.layout.fragment_about, container, false)
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        val license = view.findViewById<TextView>(R.id.license_text)
        license.text = runCatching {
            requireContext().assets.open("GPL-3.0.txt").bufferedReader().use { it.readText() }
        }.getOrElse {
            "GNU General Public License v3.0\n\nSee https://www.gnu.org/licenses/gpl-3.0.html"
        }
    }
}
