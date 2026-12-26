// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk

import android.os.Bundle
import androidx.activity.viewModels
import androidx.appcompat.app.AppCompatActivity
import androidx.appcompat.widget.Toolbar
import androidx.fragment.app.Fragment
import androidx.fragment.app.commit
import com.google.android.material.bottomnavigation.BottomNavigationView

class MainActivity : AppCompatActivity() {
    private val viewModel: ScanViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)

        val toolbar = findViewById<Toolbar>(R.id.toolbar)
        setSupportActionBar(toolbar)
        supportActionBar?.title = getString(R.string.app_name)

        val navigation = findViewById<BottomNavigationView>(R.id.bottom_navigation)
        navigation.setOnItemSelectedListener { item ->
            val fragment: Fragment = when (item.itemId) {
                R.id.nav_space -> SpaceAnalysisFragment()
                R.id.nav_large -> LargeFilesFragment()
                R.id.nav_cleanup -> CleanupFragment()
                R.id.nav_duplicates -> DuplicatesFragment()
                R.id.nav_apps -> AppsStartupFragment()
                R.id.nav_about -> AboutFragment()
                else -> return@setOnItemSelectedListener false
            }
            supportFragmentManager.commit {
                replace(R.id.content, fragment, item.itemId.toString())
            }
            true
        }

        if (savedInstanceState == null) {
            navigation.selectedItemId = R.id.nav_space
        }
    }
}
